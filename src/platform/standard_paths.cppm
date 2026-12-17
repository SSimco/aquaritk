export module aqr.platform:standard_paths;

import std;
import aqr.core;
import :notification;

namespace aqr {

/**
    Selects a filesystem location. Use data for persistent application files, config for
    settings, cache for regenerable files, state for restart state, and runtime for
    session objects such as sockets. The remaining locations are user folders.
*/
export enum class standard_location {
    data,
    config,
    cache,
    state,
    runtime,
    home,
    temporary,
    desktop,
    documents,
    downloads,
    music,
    pictures,
    videos,
};

/**
    Returns the preferred absolute directory for writes, or empty if unavailable. The
    directory may need to be created. Pass a reverse-DNS application ID, such as
    org.example.notes, to scope data, config, cache, state and runtime to that application.
    The ID must also be a valid Windows directory name. An empty ID selects the shared base.
*/
export std::optional<std::filesystem::path> writable_location(standard_location location, std::string_view app_id = {});

/**
    Returns the absolute directories to search in priority order, starting with
    writable_location() when available. Entries can include directories that do not exist.
    This query and writable_location() work before aqr::run and leave the filesystem untouched.
*/
export std::vector<std::filesystem::path> standard_locations(standard_location location, std::string_view app_id = {});

/**
    Returns the first existing regular file in the search order, or empty if none is found.
    The name must be a nonempty relative path without parent-directory components.
*/
export std::optional<std::filesystem::path> locate_file(
    standard_location location, const std::filesystem::path& name, std::string_view app_id = {}
);

/**
    Returns all regular files matching a nonempty relative path without parent-directory
    components, in the same order as standard_locations().
*/
export std::vector<std::filesystem::path> locate_files(
    standard_location location, const std::filesystem::path& name, std::string_view app_id = {}
);

/**
    Returns the running executable's absolute parent directory, for locating files packaged
    beside it. Returns empty if the platform cannot determine the executable path.
*/
export std::optional<std::filesystem::path> executable_directory();

}

namespace aqr::detail {

std::filesystem::path app_directory(std::filesystem::path base, std::string_view app_id);
std::filesystem::path native_writable_location(standard_location location, std::string_view app_id);
std::vector<std::filesystem::path> native_system_locations(standard_location location);
std::filesystem::path process_executable_path();

namespace {

bool reserved_windows_app_name(std::string_view app_id) {
    std::string first(app_id.substr(0, app_id.find('.')));
    std::ranges::transform(first, first.begin(), [](char c) { return c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c; });
    return first == "CON" || first == "PRN" || first == "AUX" || first == "NUL" ||
           (first.size() == 4 && (first.starts_with("COM") || first.starts_with("LPT")) && first.back() >= '1' && first.back() <= '9');
}

std::string_view location_app_id(standard_location location, std::string_view app_id) {
    require(app_id.empty() || (valid_app_id(app_id) && !reserved_windows_app_name(app_id)), "Expected a portable reverse-DNS application ID.");

    switch (location) {
    case standard_location::data:
    case standard_location::config:
    case standard_location::cache:
    case standard_location::state:
    case standard_location::runtime:
        return app_id;
    default:
        return {};
    }
}

std::filesystem::path writable_directory(standard_location location, std::string_view app_id) {
    if (location == standard_location::temporary) {
        std::error_code error;
        return std::filesystem::temp_directory_path(error);
    }

    return native_writable_location(location, app_id);
}

std::filesystem::path absolute_directory(std::filesystem::path directory) {
    if (!directory.is_absolute()) {
        return {};
    }

    while (!directory.has_filename() && directory != directory.root_path()) {
        directory = directory.parent_path();
    }

    return directory;
}

void append_directory(std::vector<std::filesystem::path>& directories, std::filesystem::path directory) {
    directory = absolute_directory(std::move(directory));

    if (!directory.empty() && std::ranges::find(directories, directory) == directories.end()) {
        directories.push_back(std::move(directory));
    }
}

std::vector<std::filesystem::path> search_files(
    standard_location location, const std::filesystem::path& name, std::string_view app_id, bool first_only
) {
    require(!name.empty() && !name.has_root_path() && name.native().find(std::filesystem::path::value_type{}) == std::filesystem::path::string_type::npos && std::ranges::none_of(name, [](const auto& component) { return component == ".."; }), "Expected a nonempty relative file path without parent directories.");

    std::vector<std::filesystem::path> matches;

    for (const auto& directory : standard_locations(location, app_id)) {
        auto path = directory / name;
        std::error_code error;

        if (std::filesystem::is_regular_file(path, error)) {
            matches.push_back(std::move(path));

            if (first_only) {
                break;
            }
        }
    }

    return matches;
}

}

std::filesystem::path app_directory(std::filesystem::path base, std::string_view app_id) {
    if (!base.empty() && !app_id.empty()) {
        base /= app_id;
    }

    return base;
}

}

namespace aqr {

std::optional<std::filesystem::path> writable_location(standard_location location, std::string_view app_id) {
    auto directory = detail::absolute_directory(detail::writable_directory(location, detail::location_app_id(location, app_id)));
    return directory.empty() ? std::nullopt : std::optional(std::move(directory));
}

std::vector<std::filesystem::path> standard_locations(standard_location location, std::string_view app_id) {
    app_id = detail::location_app_id(location, app_id);
    std::vector<std::filesystem::path> directories;
    detail::append_directory(directories, detail::writable_directory(location, app_id));

    for (auto& directory : detail::native_system_locations(location)) {
        detail::append_directory(directories, detail::app_directory(std::move(directory), app_id));
    }

    return directories;
}

std::optional<std::filesystem::path> locate_file(standard_location location, const std::filesystem::path& name, std::string_view app_id) {
    auto matches = detail::search_files(location, name, app_id, true);
    return matches.empty() ? std::nullopt : std::optional(std::move(matches.front()));
}

std::vector<std::filesystem::path> locate_files(standard_location location, const std::filesystem::path& name, std::string_view app_id) {
    return detail::search_files(location, name, app_id, false);
}

std::optional<std::filesystem::path> executable_directory() {
    const auto executable = detail::process_executable_path();
    return executable.is_absolute() ? std::optional(executable.parent_path()) : std::nullopt;
}

}
