#include <catch2/catch_test_macros.hpp>

#include "harness/harness.hpp"

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <knownfolders.h>
#include <shlobj.h>
#else
#include <cstdlib>

#if defined(__FreeBSD__)
#include <climits>
#include <sys/auxv.h>
#endif
#endif

import std;
import aqr;

namespace {

using aqr::standard_location;
using aqr::standard_locations;
using aqr::writable_location;
using std::filesystem::path;

constexpr auto paths_test_app = "org.example.paths";

#if defined(_WIN32)
path paths_test_known_folder(REFKNOWNFOLDERID id) {
    wchar_t* value = nullptr;
    const auto status = SHGetKnownFolderPath(id, KF_FLAG_DONT_VERIFY, nullptr, &value);
    const std::unique_ptr<wchar_t, decltype(&CoTaskMemFree)> folder(value, CoTaskMemFree);
    REQUIRE(SUCCEEDED(status));
    REQUIRE(static_cast<bool>(folder));
    return path(folder.get());
}
#else
class paths_test_environment {
public:
    paths_test_environment(const char* name, std::optional<std::string> value) : name_(name) {
        if (const char* previous = std::getenv(name)) {
            previous_ = previous;
        }

        const int status = value ? setenv(name, value->c_str(), 1) : unsetenv(name);
        REQUIRE(status == 0);
    }

    ~paths_test_environment() {
        if (previous_) {
            setenv(name_, previous_->c_str(), 1);
        } else {
            unsetenv(name_);
        }
    }

    paths_test_environment(const paths_test_environment&) = delete;
    paths_test_environment& operator=(const paths_test_environment&) = delete;

private:
    const char* name_;
    std::optional<std::string> previous_;
};

class paths_test_directory {
public:
    paths_test_directory() {
        auto pattern = (std::filesystem::temp_directory_path() / "aqr-paths-XXXXXX").string();
        REQUIRE(mkdtemp(pattern.data()));
        root = pattern;
    }

    ~paths_test_directory() {
        std::error_code error;
        std::filesystem::remove_all(root, error);
    }

    paths_test_directory(const paths_test_directory&) = delete;
    paths_test_directory& operator=(const paths_test_directory&) = delete;

    path root;
};
#endif

}

TEST_CASE("standard_paths.executable_and_temporary") {
    const auto executable = aqr::executable_directory();
    REQUIRE(executable);
    CHECK(executable->is_absolute());
    const auto temporary = writable_location(standard_location::temporary);
    REQUIRE(temporary);
    CHECK(temporary->is_absolute());
    CHECK(std::filesystem::equivalent(*temporary, std::filesystem::temp_directory_path()));

#if defined(_WIN32)
    std::wstring image(32768, L'\0');
    const auto length = GetModuleFileNameW(nullptr, image.data(), static_cast<DWORD>(image.size()));
    REQUIRE(length > 0);
    REQUIRE(length < image.size());
    image.resize(length);
    CHECK(*executable == path(image).parent_path());
#elif defined(__FreeBSD__)
    std::array<char, PATH_MAX> image{};
    REQUIRE(elf_aux_info(AT_EXECPATH, image.data(), static_cast<int>(image.size())) == 0);
    CHECK(*executable == std::filesystem::canonical(image.data()).parent_path());
#else
    CHECK(*executable == std::filesystem::canonical("/proc/self/exe").parent_path());
#endif
}

TEST_CASE("standard_paths.invalid_arguments") {
    CHECK_ABORTS(std::ignore = writable_location(standard_location::data, "org.example/app"));
    CHECK_ABORTS(std::ignore = standard_locations(standard_location::config, "Com1.example"));
    CHECK_ABORTS(std::ignore = aqr::locate_file(standard_location::data, path()));
    CHECK_ABORTS(std::ignore = aqr::locate_file(standard_location::data, std::filesystem::current_path()));
    CHECK_ABORTS(std::ignore = aqr::locate_files(standard_location::data, "assets/../other"));
    CHECK_ABORTS(std::ignore = aqr::locate_file(standard_location::data, path(std::string("file\0extra", 10))));

#if defined(_WIN32)
    CHECK_ABORTS(std::ignore = aqr::locate_file(standard_location::data, "C:assets/file"));
    CHECK_ABORTS(std::ignore = aqr::locate_file(standard_location::data, "\\assets\\file"));
#endif
}

#if defined(_WIN32)
TEST_CASE("standard_paths.windows_known_folders") {
    const auto roaming = paths_test_known_folder(FOLDERID_RoamingAppData);
    const auto local = paths_test_known_folder(FOLDERID_LocalAppData);
    const auto system = paths_test_known_folder(FOLDERID_ProgramData);
    CHECK(writable_location(standard_location::data) == roaming);
    CHECK(writable_location(standard_location::home) == paths_test_known_folder(FOLDERID_Profile));
    CHECK(writable_location(standard_location::downloads, paths_test_app) == paths_test_known_folder(FOLDERID_Downloads));
    CHECK(writable_location(standard_location::cache) == local / "cache");
    CHECK(writable_location(standard_location::state, paths_test_app) == local / paths_test_app / "State");
    CHECK_FALSE(writable_location(standard_location::runtime, paths_test_app));
    CHECK(standard_locations(standard_location::runtime).empty());
    CHECK(standard_locations(standard_location::data, paths_test_app) == std::vector<path>{roaming / paths_test_app, system / paths_test_app});
    CHECK(standard_locations(standard_location::config, paths_test_app) == std::vector<path>{local / paths_test_app, system / paths_test_app});
}
#else
TEST_CASE("standard_paths.xdg_defaults") {
    const paths_test_directory fixture;
    const auto home = fixture.root / "home";
    const paths_test_environment set_home("HOME", home.string());
    const paths_test_environment data("XDG_DATA_HOME", std::nullopt);
    const paths_test_environment data_dirs("XDG_DATA_DIRS", std::nullopt);
    const paths_test_environment config("XDG_CONFIG_HOME", "relative");
    const paths_test_environment config_dirs("XDG_CONFIG_DIRS", "");
    const paths_test_environment cache("XDG_CACHE_HOME", "");
    const paths_test_environment state("XDG_STATE_HOME", std::nullopt);
    const paths_test_environment runtime("XDG_RUNTIME_DIR", std::nullopt);

    CHECK(writable_location(standard_location::data, paths_test_app) == home / ".local/share" / paths_test_app);
    CHECK(standard_locations(standard_location::data) == std::vector<path>{home / ".local/share", "/usr/local/share", "/usr/share"});
#if defined(__FreeBSD__)
    CHECK(standard_locations(standard_location::config) == std::vector<path>{home / ".config", "/usr/local/etc/xdg", "/etc/xdg"});
#else
    CHECK(standard_locations(standard_location::config) == std::vector<path>{home / ".config", "/etc/xdg"});
#endif
    CHECK(writable_location(standard_location::cache) == home / ".cache");
    CHECK(writable_location(standard_location::state) == home / ".local/state");
    CHECK(writable_location(standard_location::home) == home);
    CHECK(writable_location(standard_location::downloads, paths_test_app) == home / "Downloads");
    CHECK_FALSE(writable_location(standard_location::runtime));
    CHECK_FALSE(std::filesystem::exists(home));
}

TEST_CASE("standard_paths.xdg_search") {
    const paths_test_directory fixture;
    const auto user = fixture.root / "user";
    const auto first = fixture.root / "first";
    const auto second = fixture.root / "second";
    const auto cache = fixture.root / "cache";
    const auto state = fixture.root / "state";
    const paths_test_environment data_home("XDG_DATA_HOME", user.string() + "/");
    const paths_test_environment data_dirs("XDG_DATA_DIRS", std::format("relative:{}:{}::{}:{}", user.string(), first.string(), first.string() + "/", second.string()));
    const paths_test_environment config_home("XDG_CONFIG_HOME", (fixture.root / "config").string());
    const paths_test_environment config_dirs("XDG_CONFIG_DIRS", "relative::.");
    const paths_test_environment cache_home("XDG_CACHE_HOME", cache.string());
    const paths_test_environment state_home("XDG_STATE_HOME", state.string());

    CHECK(writable_location(standard_location::data) == user);
    CHECK(writable_location(standard_location::cache, paths_test_app) == cache / paths_test_app);
    CHECK(writable_location(standard_location::state, paths_test_app) == state / paths_test_app);
    CHECK(standard_locations(standard_location::config) == std::vector<path>{fixture.root / "config"});
    CHECK(standard_locations(standard_location::data, paths_test_app) == std::vector<path>{user / paths_test_app, first / paths_test_app, second / paths_test_app});

    const path name = "assets/palette.json";
    const auto user_file = user / paths_test_app / name;
    const auto first_file = first / paths_test_app / name;
    const auto second_file = second / paths_test_app / name;
    std::filesystem::create_directories(user_file);
    std::filesystem::create_directories(first_file.parent_path());
    std::filesystem::create_directories(second_file.parent_path());
    REQUIRE(std::ofstream(first_file).put('1'));
    std::filesystem::create_symlink(first_file, second_file);

    CHECK(aqr::locate_file(standard_location::data, name, paths_test_app) == first_file);
    CHECK(aqr::locate_files(standard_location::data, name, paths_test_app) == std::vector<path>{first_file, second_file});
    CHECK_FALSE(aqr::locate_file(standard_location::data, name));
    CHECK(aqr::locate_files(standard_location::data, "missing", paths_test_app).empty());

    REQUIRE(std::filesystem::remove(user_file));
    REQUIRE(std::ofstream(user_file).put('0'));
    CHECK(aqr::locate_file(standard_location::data, name, paths_test_app) == user_file);
}

TEST_CASE("standard_paths.xdg_user_directories") {
    const paths_test_directory fixture;
    const auto home = fixture.root / "home";
    const auto config = fixture.root / "config";
    const paths_test_environment set_home("HOME", home.string());
    const paths_test_environment set_config("XDG_CONFIG_HOME", config.string());
    std::filesystem::create_directories(config);
    std::ofstream file(config / "user-dirs.dirs");
    REQUIRE(file << "  XDG_DESKTOP_DIR=\"$HOME/Work Desk\" # redirected\n"
                 << "# XDG_DOCUMENTS_DIR=\"/ignored\"\n"
                 << "XDG_DOCUMENTS_DIR=\"/shared/Docs\"\n"
                 << "XDG_DOWNLOAD_DIR=\"$HOME/\"\n"
                 << "XDG_MUSIC_DIR=\"relative\"\n"
                 << "XDG_PICTURES_DIR=\"$HOME/Photo \\\"sets\\\" \\$\"\n"
                 << "XDG_VIDEOS_DIR=\"/unterminated\n");
    file.close();

    CHECK(writable_location(standard_location::desktop) == home / "Work Desk");
    CHECK(writable_location(standard_location::documents) == path("/shared/Docs"));
    CHECK(writable_location(standard_location::downloads) == home);
    CHECK(writable_location(standard_location::music) == home / "Music");
    CHECK(writable_location(standard_location::pictures) == home / "Photo \"sets\" $");
    CHECK(writable_location(standard_location::videos) == home / "Videos");
}

TEST_CASE("standard_paths.xdg_runtime") {
    const paths_test_directory fixture;
    const paths_test_environment set_runtime("XDG_RUNTIME_DIR", fixture.root.string());
    using enum std::filesystem::perms;
    std::filesystem::permissions(fixture.root, owner_all);

    CHECK(writable_location(standard_location::runtime) == fixture.root);
    CHECK(writable_location(standard_location::runtime, paths_test_app) == fixture.root / paths_test_app);
    CHECK_FALSE(std::filesystem::exists(fixture.root / paths_test_app));

    std::filesystem::permissions(fixture.root, owner_all | group_read);
    CHECK_FALSE(writable_location(standard_location::runtime));
}
#endif
