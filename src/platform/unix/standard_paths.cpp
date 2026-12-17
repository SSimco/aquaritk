module;

#include <cerrno>
#include <pwd.h>
#include <sys/stat.h>
#include <unistd.h>

#if defined(__FreeBSD__)
#include <sys/types.h>

#include <sys/sysctl.h>
#endif

module aqr.platform;

import std;
import :standard_paths;

namespace aqr::detail {

namespace {

#if defined(__FreeBSD__)
constexpr std::string_view system_config_directories = "/usr/local/etc/xdg:/etc/xdg";
#else
constexpr std::string_view system_config_directories = "/etc/xdg";
#endif

std::filesystem::path absolute_environment_path(const char* variable) {
    const char* value = std::getenv(variable);
    return value && *value == '/' ? std::filesystem::path(value) : std::filesystem::path();
}

std::filesystem::path home_directory() {
    if (auto home = absolute_environment_path("HOME"); !home.empty()) {
        return home;
    }

    std::vector<char> buffer(1024);
    struct passwd account{};
    struct passwd* result = nullptr;

    for (;;) {
        const int status = getpwuid_r(getuid(), &account, buffer.data(), buffer.size(), &result);

        if (status != ERANGE) {
            return status == 0 && result && account.pw_dir && *account.pw_dir == '/' ? std::filesystem::path(account.pw_dir) : std::filesystem::path();
        }

        buffer.resize(buffer.size() * 2);
    }
}

std::filesystem::path xdg_home(const char* variable, std::string_view fallback) {
    if (auto directory = absolute_environment_path(variable); !directory.empty()) {
        return directory;
    }

    return app_directory(home_directory(), fallback);
}

std::filesystem::path runtime_directory() {
    auto directory = absolute_environment_path("XDG_RUNTIME_DIR");
    struct stat status{};

    // The XDG base directory specification requires a private runtime directory owned by the user.
    if (directory.empty() || stat(directory.c_str(), &status) != 0 || !S_ISDIR(status.st_mode) || status.st_uid != geteuid() ||
        (status.st_mode & 07777) != 0700) {
        return {};
    }

    return directory;
}

std::string_view trim_left(std::string_view text) {
    const auto start = text.find_first_not_of(" \t\r");
    return start == std::string_view::npos ? std::string_view() : text.substr(start);
}

std::filesystem::path user_directory_value(std::string_view value, const std::filesystem::path& home) {
    if (!value.starts_with('"')) {
        return {};
    }

    value.remove_prefix(1);
    std::string path;

    if (value.starts_with("$HOME/")) {
        if (home.empty()) {
            return {};
        }

        path = home.native();
        path += '/';
        value.remove_prefix(6);
    } else if (!value.starts_with('/')) {
        return {};
    }

    for (std::size_t i = 0; i < value.size(); ++i) {
        const char character = value[i];

        if (character == '"') {
            const auto remainder = trim_left(value.substr(i + 1));
            return remainder.empty() || remainder.starts_with('#') ? std::filesystem::path(path) : std::filesystem::path();
        }

        if (character == '\\' && i + 1 < value.size() && std::string_view("\\\"$`").contains(value[i + 1])) {
            path += value[++i];
        } else {
            path += character;
        }
    }

    return {};
}

std::filesystem::path user_directory(std::string_view key, std::string_view fallback) {
    const auto home = home_directory();
    const auto config = xdg_home("XDG_CONFIG_HOME", ".config");
    auto directory = app_directory(home, fallback);

    if (config.empty()) {
        return directory;
    }

    std::ifstream input(config / "user-dirs.dirs");
    std::string line;

    // xdg-user-dirs writes shell assignments. Read only the quoted path and the initial $HOME prefix.
    while (std::getline(input, line)) {
        auto entry = trim_left(line);

        if (!entry.starts_with(key)) {
            continue;
        }

        entry = trim_left(entry.substr(key.size()));

        if (!entry.starts_with('=')) {
            continue;
        }

        if (auto configured = user_directory_value(trim_left(entry.substr(1)), home); !configured.empty()) {
            directory = std::move(configured);
        }
    }

    return directory;
}

std::vector<std::filesystem::path> xdg_system_directories(const char* variable, std::string_view fallback) {
    const char* value = std::getenv(variable);
    const std::string_view list = value && *value ? std::string_view(value) : fallback;
    std::vector<std::filesystem::path> directories;

    for (const auto& entry : list | std::views::split(':')) {
        if (!entry.empty() && entry.front() == '/') {
            directories.emplace_back(entry.begin(), entry.end());
        }
    }

    return directories;
}

}

std::filesystem::path native_writable_location(standard_location location, std::string_view app_id) {
    switch (location) {
    case standard_location::data:
        return app_directory(xdg_home("XDG_DATA_HOME", ".local/share"), app_id);
    case standard_location::config:
        return app_directory(xdg_home("XDG_CONFIG_HOME", ".config"), app_id);
    case standard_location::cache:
        return app_directory(xdg_home("XDG_CACHE_HOME", ".cache"), app_id);
    case standard_location::state:
        return app_directory(xdg_home("XDG_STATE_HOME", ".local/state"), app_id);
    case standard_location::runtime:
        return app_directory(runtime_directory(), app_id);
    case standard_location::home:
        return home_directory();
    case standard_location::desktop:
        return user_directory("XDG_DESKTOP_DIR", "Desktop");
    case standard_location::documents:
        return user_directory("XDG_DOCUMENTS_DIR", "Documents");
    case standard_location::downloads:
        return user_directory("XDG_DOWNLOAD_DIR", "Downloads");
    case standard_location::music:
        return user_directory("XDG_MUSIC_DIR", "Music");
    case standard_location::pictures:
        return user_directory("XDG_PICTURES_DIR", "Pictures");
    case standard_location::videos:
        return user_directory("XDG_VIDEOS_DIR", "Videos");
    case standard_location::temporary:
        return {};
    }

    return {};
}

std::vector<std::filesystem::path> native_system_locations(standard_location location) {
    switch (location) {
    case standard_location::data:
        return xdg_system_directories("XDG_DATA_DIRS", "/usr/local/share:/usr/share");
    case standard_location::config:
        return xdg_system_directories("XDG_CONFIG_DIRS", system_config_directories);
    default:
        return {};
    }
}

std::filesystem::path process_executable_path() {
#if defined(__FreeBSD__)
    const std::array name{CTL_KERN, KERN_PROC, KERN_PROC_PATHNAME, -1};
    std::size_t size = 0;

    if (sysctl(name.data(), name.size(), nullptr, &size, nullptr, 0) != 0) {
        return {};
    }

    std::string executable(size, '\0');

    if (sysctl(name.data(), name.size(), executable.data(), &size, nullptr, 0) != 0) {
        return {};
    }

    return executable.c_str();
#else
    std::error_code error;
    return std::filesystem::read_symlink("/proc/self/exe", error);
#endif
}

}
