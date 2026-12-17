#include <catch2/catch_test_macros.hpp>

#include "harness/harness.hpp"

import aqr.widgets;
import aqr.controls;
import std;
import aqr.platform;

class fake_dialogs final : public aqr::detail::file_dialog_backend {
public:
    struct shown {
        aqr::native_window_token parent;
        aqr::detail::file_dialog_options options;
        std::function<void(aqr::file_dialog_result)> on_result;
        std::optional<aqr::file_dialog_result> answer;
        std::shared_ptr<bool> closed = std::make_shared<bool>(false);
    };

    class request final : public aqr::detail::file_dialog_request {
    public:
        explicit request(std::shared_ptr<bool> closed) : closed_(std::move(closed)) {}
        ~request() override { *closed_ = true; }

    private:
        std::shared_ptr<bool> closed_;
    };

    std::vector<shown>& dialogs;
    std::vector<std::pair<aqr::native_window_token, std::string>> opened_uris;
    std::vector<std::filesystem::path> opened_paths;
    std::vector<std::filesystem::path> shown_in_folder;

    explicit fake_dialogs(std::vector<shown>& dialogs) : dialogs(dialogs) {}

    std::optional<aqr::wait_source> source() const override { return aqr::posix_wait_source{.fd = 7, .read = true, .write = false}; }
    std::optional<std::chrono::steady_clock::time_point> deadline() const override {
        return std::chrono::steady_clock::time_point(std::chrono::seconds(5));
    }

    void dispatch() override {
        for (auto& dialog : dialogs) {
            if (*dialog.closed || !dialog.answer || !dialog.on_result) {
                continue;
            }

            const auto on_result = std::exchange(dialog.on_result, nullptr);
            on_result(*std::move(dialog.answer));
        }
    }

    std::unique_ptr<aqr::detail::file_dialog_request> show(
        aqr::native_window_token parent, aqr::detail::file_dialog_options options, std::function<void(aqr::file_dialog_result)> on_result
    ) override {
        dialogs.push_back({.parent = parent, .options = std::move(options), .on_result = std::move(on_result), .answer = {}});
        return std::make_unique<request>(dialogs.back().closed);
    }

    void open_uri(aqr::native_window_token parent, const std::string& uri, std::function<void(aqr::open_result)> on_result) override {
        opened_uris.emplace_back(parent, uri);
        on_result(uri.starts_with("file:") ? aqr::open_result(std::unexpected(aqr::open_error::failed)) : aqr::open_result());
    }

    void open_path(aqr::native_window_token, const std::filesystem::path& path, std::function<void(aqr::open_result)> on_result) override {
        opened_paths.push_back(path);
        on_result({});
    }

    void show_in_folder(aqr::native_window_token, const std::filesystem::path& path, std::function<void(aqr::open_result)> on_result) override {
        shown_in_folder.push_back(path);
        on_result({});
    }
};

class dialogs_only final : public aqr::detail::file_dialog_backend {
public:
    std::optional<aqr::wait_source> source() const override { return std::nullopt; }
    std::optional<std::chrono::steady_clock::time_point> deadline() const override { return std::nullopt; }
    void dispatch() override {}
    std::unique_ptr<aqr::detail::file_dialog_request> show(aqr::native_window_token, aqr::detail::file_dialog_options, std::function<void(aqr::file_dialog_result)>) override {
        return nullptr;
    }
};

void install(std::vector<fake_dialogs::shown>& dialogs) {
    auto& host = aqr::detail::file_dialogs();
    host.parent = [] { return aqr::native_window_token(); };
    host.backend = std::make_unique<fake_dialogs>(dialogs);
}

TEST_CASE("file_dialog.unavailable_outside_run") {
    std::optional<aqr::file_dialog_result> received;
    auto dialog = aqr::open_file({}, [&](aqr::file_dialog_result result) { received = std::move(result); });
    CHECK(received.has_value());
    CHECK((received && !received->has_value() && received->error() == aqr::file_dialog_error::unavailable));
    dialog.close();
}

TEST_CASE("file_dialog.open_file") {
    std::vector<fake_dialogs::shown> dialogs;
    aqr::detail::file_dialog_scope scope([] { return aqr::native_window_token(); });
    install(dialogs);

    aqr::signal chosen = std::vector<std::filesystem::path>{};
    std::optional<std::size_t> chosen_filter;
    const auto dialog = aqr::open_file(
        {
            .title = "Open Image",
            .accept_label = {},
            .filters = {{.name = "Images", .patterns = {"*.png"}, .mime_types = {"image/jpeg"}}},
            .folder = "/tmp",
            .multiple = true,
        },
        [chosen, &chosen_filter](aqr::file_dialog_result result) {
            chosen_filter = result.filter;

            if (result) {
                chosen.set(*std::move(result));
            }
        }
    );

    CHECK(dialogs.size() == 1);

    if (dialogs.size() != 1) {
        return;
    }

    const auto& options = dialogs[0].options;
    CHECK(!dialogs[0].parent.valid());
    CHECK(options.kind == aqr::detail::file_dialog_kind::open_file);
    CHECK(options.title == "Open Image");
    CHECK(options.filters.size() == 1);
    CHECK(options.filters[0].patterns == std::vector<std::string>{"*.png"});
    CHECK(options.folder == "/tmp");
    CHECK(options.multiple);
    CHECK(options.modal);

    aqr::file_dialog_result answer = std::vector<std::filesystem::path>{"/tmp/a.png", "/tmp/b.jpg"};
    answer.filter = 0;
    dialogs[0].answer = std::move(answer);
    CHECK(chosen().empty());
    aqr::detail::dispatch_file_dialogs();
    CHECK(chosen() == std::vector<std::filesystem::path>{"/tmp/a.png", "/tmp/b.jpg"});
    CHECK(chosen_filter == 0);
}

TEST_CASE("file_dialog.folder_and_save_options") {
    std::vector<fake_dialogs::shown> dialogs;
    aqr::detail::file_dialog_scope scope([] { return aqr::native_window_token(); });
    install(dialogs);

    const auto folder = aqr::open_folder({.title = "Pick", .modal = false}, [](aqr::file_dialog_result) {});
    const auto save = aqr::save_file({.filters = {{.name = "Text", .patterns = {"*.txt"}}}, .name = "notes.txt", .file = "/tmp/old.txt"}, [](aqr::file_dialog_result) {});

    CHECK(dialogs.size() == 2);

    if (dialogs.size() != 2) {
        return;
    }

    CHECK(dialogs[0].options.kind == aqr::detail::file_dialog_kind::open_folder);
    CHECK(dialogs[0].options.title == "Pick");
    CHECK(!dialogs[0].options.modal);
    CHECK(dialogs[0].options.filters.empty());
    CHECK(dialogs[1].options.kind == aqr::detail::file_dialog_kind::save_file);
    CHECK(dialogs[1].options.title == "Save File");
    CHECK(dialogs[1].options.name == "notes.txt");
    CHECK(dialogs[1].options.file == "/tmp/old.txt");
    CHECK(dialogs[0].options.file.empty());
    CHECK(!dialogs[1].options.multiple);
}

TEST_CASE("file_dialog.close_skips_callback") {
    std::vector<fake_dialogs::shown> dialogs;
    aqr::detail::file_dialog_scope scope([] { return aqr::native_window_token(); });
    install(dialogs);

    bool called = false;
    auto dialog = aqr::save_file({}, [&](aqr::file_dialog_result) { called = true; });
    CHECK(dialogs.size() == 1);

    if (dialogs.size() != 1) {
        return;
    }

    CHECK(!*dialogs[0].closed);

    dialog = aqr::save_file({}, [](aqr::file_dialog_result) {});
    CHECK(*dialogs[0].closed);
    CHECK(!*dialogs[1].closed);
    dialog.close();
    CHECK(*dialogs[1].closed);

    dialogs[0].answer = std::vector<std::filesystem::path>{"/tmp/a.txt"};
    aqr::detail::dispatch_file_dialogs();
    CHECK(!called);
}

TEST_CASE("file_dialog.wait_sources") {
    std::vector<aqr::wait_source> sources;
    std::optional<std::chrono::steady_clock::time_point> deadline = std::chrono::steady_clock::time_point(std::chrono::seconds(9));
    aqr::detail::wait_for_file_dialogs(sources, deadline);
    CHECK(sources.empty());

    std::vector<fake_dialogs::shown> dialogs;
    aqr::detail::file_dialog_scope scope([] { return aqr::native_window_token(); });
    install(dialogs);
    aqr::detail::wait_for_file_dialogs(sources, deadline);
    CHECK(sources.size() == 1);
    CHECK(std::get<aqr::posix_wait_source>(sources[0]).fd == 7);
    CHECK(deadline == std::chrono::steady_clock::time_point(std::chrono::seconds(5)));
}

TEST_CASE("file_dialog.scope_ends") {
    std::vector<fake_dialogs::shown> dialogs;
    std::optional<aqr::file_dialog_result> received;
    aqr::file_dialog dialog;
    {
        aqr::detail::file_dialog_scope scope([] { return aqr::native_window_token(); });
        install(dialogs);
    }
    CHECK(!aqr::detail::file_dialogs().parent);
    CHECK(!aqr::detail::file_dialogs().backend);
    dialog = aqr::open_file({}, [&](aqr::file_dialog_result result) { received = std::move(result); });
    CHECK(dialogs.empty());
    CHECK((received && !received->has_value()));
}

TEST_CASE("file_dialog.parent_scope") {
    std::vector<fake_dialogs::shown> dialogs;
    aqr::detail::file_dialog_scope scope([] { return aqr::native_window_token(); });
    install(dialogs);
    int parent_calls = 0;
    aqr::detail::file_dialogs().parent = [&] {
        ++parent_calls;
        return aqr::native_window_token();
    };
    int other_calls = 0;
    const auto other = [&] {
        ++other_calls;
        return aqr::native_window_token();
    };
    {
        const aqr::detail::file_dialog_parent_scope parent(other);
        const auto dialog = aqr::open_file({}, [](const aqr::file_dialog_result&) {});
    }
    const auto dialog = aqr::open_file({}, [](const aqr::file_dialog_result&) {});
    CHECK(dialogs.size() == 2);

    if (dialogs.size() != 2) {
        return;
    }

    CHECK(other_calls == 1);
    CHECK(parent_calls == 1);

    try {
        const aqr::detail::file_dialog_parent_scope parent(other);
        throw std::runtime_error("callback failed");
    } catch (const std::runtime_error&) {
        aqr::detail::file_dialogs().parent();
        CHECK(parent_calls == 2);
        CHECK(other_calls == 1);
    }
}

TEST_CASE("file_dialog.requires_callback") {
    CHECK_ABORTS(auto dialog = aqr::open_file({}, nullptr));
}

TEST_CASE("file_dialog.result_callback_aborts") {
    const auto callback = [](aqr::file_dialog_result) { throw std::runtime_error("File dialog callback"); };
    CHECK_ABORTS(auto dialog = aqr::open_file({}, callback));

    std::vector<fake_dialogs::shown> dialogs;
    aqr::detail::file_dialog_scope scope([] { return aqr::native_window_token(); });
    install(dialogs);
    const auto dialog = aqr::open_file({}, callback);
    REQUIRE(dialogs.size() == 1);
    dialogs.front().answer = std::vector<std::filesystem::path>{};
    CHECK_ABORTS(aqr::detail::dispatch_file_dialogs());
}

TEST_CASE("file_dialog.open_uri") {
    std::optional<aqr::open_result> received;
    aqr::open_uri("https://example.com", [&](aqr::open_result result) { received = result; });
    CHECK((received && !received->has_value() && received->error() == aqr::open_error::unavailable));
    aqr::open_uri("https://example.com");

    std::vector<fake_dialogs::shown> dialogs;
    aqr::detail::file_dialog_scope scope([] { return aqr::native_window_token(); });
    install(dialogs);
    const auto& fake = static_cast<fake_dialogs&>(*aqr::detail::file_dialogs().backend);
    received.reset();
    aqr::open_uri("https://example.com", [&](aqr::open_result result) { received = result; });
    CHECK((received && received->has_value()));
    aqr::open_uri("file:///tmp/notes.txt", [&](aqr::open_result result) { received = result; });
    CHECK((received && !received->has_value() && received->error() == aqr::open_error::failed));
    CHECK(fake.opened_uris.size() == 2);
    CHECK(fake.opened_uris.front() == std::pair<aqr::native_window_token, std::string>({}, "https://example.com"));

    aqr::detail::file_dialogs().backend = std::make_unique<dialogs_only>();
    received.reset();
    aqr::open_uri("https://example.com", [&](aqr::open_result result) { received = result; });
    CHECK((received && !received->has_value() && received->error() == aqr::open_error::unavailable));
}

TEST_CASE("file_dialog.open_path_and_folder") {
    const auto unavailable = [](const std::optional<aqr::open_result>& result) {
        return result && !result->has_value() && result->error() == aqr::open_error::unavailable;
    };
    std::optional<aqr::open_result> received;
    aqr::open_path("/tmp/notes.txt", [&](aqr::open_result result) { received = result; });
    CHECK(unavailable(received));
    received.reset();
    aqr::show_in_folder("/tmp/notes.txt", [&](aqr::open_result result) { received = result; });
    CHECK(unavailable(received));

    std::vector<fake_dialogs::shown> dialogs;
    aqr::detail::file_dialog_scope scope([] { return aqr::native_window_token(); });
    install(dialogs);
    const auto& fake = static_cast<fake_dialogs&>(*aqr::detail::file_dialogs().backend);
    aqr::open_path("/tmp/notes.txt");
    aqr::show_in_folder("/tmp/photos");
    CHECK(fake.opened_paths == std::vector<std::filesystem::path>{"/tmp/notes.txt"});
    CHECK(fake.shown_in_folder == std::vector<std::filesystem::path>{"/tmp/photos"});
    CHECK(fake.opened_uris.empty());

    aqr::detail::file_dialogs().backend = std::make_unique<dialogs_only>();
    received.reset();
    aqr::show_in_folder("/tmp/photos", [&](aqr::open_result result) { received = result; });
    CHECK(unavailable(received));
}

TEST_CASE("file_dialog.portal_missing_file") {
    auto portal = aqr::detail::connect_file_dialogs();

    if (!portal) {
        std::println("Skipping portal tests: {}", portal.error());
        return;
    }

    std::vector<aqr::open_result> received;
    const std::filesystem::path missing = "/nonexistent/aqr-test/notes.txt";
    (*portal)->open_path({}, missing, [&](aqr::open_result result) { received.push_back(result); });
    (*portal)->show_in_folder({}, missing, [&](aqr::open_result result) { received.push_back(result); });
    CHECK(received.empty());
    const auto before = std::chrono::steady_clock::now();
    const auto due = (*portal)->deadline();
    CHECK((due && *due <= std::chrono::steady_clock::now() && *due >= before));
    (*portal)->dispatch();
    CHECK(received.size() == 2);
    CHECK(std::ranges::all_of(received, [](const aqr::open_result& result) { return !result && result.error() == aqr::open_error::failed; }));
}

TEST_CASE("file_dialog.choices") {
    std::vector<fake_dialogs::shown> dialogs;
    aqr::detail::file_dialog_scope scope([] { return aqr::native_window_token(); });
    install(dialogs);

    const std::vector<aqr::file_choice> choices = {
        {.id = "encoding", .label = "Encoding", .options = {{"utf8", "UTF-8"}, {"latin1", "Latin-1"}}, .selected = "utf8"},
        {.id = "read_only", .label = "Read only", .options = {}, .selected = "false"},
    };
    const auto open = aqr::open_file({.choices = choices}, [](aqr::file_dialog_result) {});
    const auto folder = aqr::open_folder({.choices = choices}, [](aqr::file_dialog_result) {});
    const auto save = aqr::save_file({.choices = choices}, [](aqr::file_dialog_result) {});
    CHECK(dialogs.size() == 3);

    for (const auto& dialog : dialogs) {
        CHECK(dialog.options.choices == choices);
    }

    using answer = std::pair<std::string, std::string>;
    const std::array answers = {answer{"read_only", "true"}, answer{"unknown", "x"}, answer{"encoding", "latin1"}};
    CHECK(aqr::detail::chosen_values(choices, answers) == std::vector<std::string>{"latin1", "true"});
    CHECK(aqr::detail::chosen_values(choices, {}) == std::vector<std::string>{"utf8", "false"});
    CHECK(aqr::detail::chosen_values({}, answers).empty());
}

TEST_CASE("file_dialog.modal_blocks_parent") {
    std::vector<fake_dialogs::shown> dialogs;
    aqr::detail::file_dialog_scope scope([] { return aqr::native_window_token(); });
    install(dialogs);
    const auto blocked = [] { return aqr::detail::modal_file_dialog_over(aqr::native_window_token()); };

    std::optional<bool> blocked_in_callback;
    auto answered = aqr::open_file({}, [&](aqr::file_dialog_result) { blocked_in_callback = blocked(); });
    CHECK(blocked());
    dialogs.back().answer = aqr::file_dialog_result(std::vector<std::filesystem::path>{});
    aqr::detail::dispatch_file_dialogs();
    CHECK(blocked_in_callback == false);
    CHECK(!blocked());

    auto closed = aqr::save_file({}, [](aqr::file_dialog_result) {});
    CHECK(blocked());
    closed.close();
    CHECK(!blocked());

    {
        const auto dropped = aqr::open_folder({}, [](aqr::file_dialog_result) {});
        CHECK(blocked());
    }

    CHECK(!blocked());

    auto pending = aqr::open_file({}, [](aqr::file_dialog_result) {});
    pending = aqr::open_file({}, [](aqr::file_dialog_result) {});
    CHECK(blocked());
    pending.close();
    CHECK(!blocked());

    const auto free = aqr::open_file({.modal = false}, [](aqr::file_dialog_result) {});
    CHECK(!blocked());
}
