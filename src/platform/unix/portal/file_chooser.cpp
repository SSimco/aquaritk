module;

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <unistd.h>

#include "aqr_sd_bus.h"

module aqr.platform;

import std;

namespace aqr::detail {

constexpr const char* portal_service = "org.freedesktop.portal.Desktop";
constexpr const char* portal_path = "/org/freedesktop/portal/desktop";
constexpr const char* file_chooser_interface = "org.freedesktop.portal.FileChooser";
constexpr const char* request_interface = "org.freedesktop.portal.Request";
constexpr const char* open_uri_interface = "org.freedesktop.portal.OpenURI";
constexpr const char* screenshot_interface = "org.freedesktop.portal.Screenshot";
constexpr const char* properties_interface = "org.freedesktop.DBus.Properties";
constexpr const char* documents_service = "org.freedesktop.portal.Documents";
constexpr const char* documents_path = "/org/freedesktop/portal/documents";
constexpr const char* file_transfer_interface = "org.freedesktop.portal.FileTransfer";

constexpr std::uint32_t pick_color_version = 2;

constexpr std::uint32_t response_success = 0;
constexpr std::uint32_t response_cancelled = 1;

// The FileChooser portal encodes each filter pattern or MIME type as a (us) pair.
constexpr std::uint32_t glob_filter = 0;
constexpr std::uint32_t mime_type_filter = 1;

struct portal_connection;

struct portal_dialog {
    portal_connection* connection = nullptr;
    std::function<std::function<void()>(sd_bus_message*)> read_response;
    std::function<std::function<void()>(const sd_bus_error*)> read_error;
    std::function<void()> result;
    bool finished = false;
    std::string path;
    sd_bus_slot* call = nullptr;
    sd_bus_slot* response = nullptr;
    bool awaiting_reply = false;
    bool closed = false;

    portal_dialog() = default;
    portal_dialog(const portal_dialog&) = delete;
    portal_dialog& operator=(const portal_dialog&) = delete;
    ~portal_dialog() {
        sd_bus_slot_unref(response);
        sd_bus_slot_unref(call);
    }

    void finish(std::function<void()> deliver);
    void fail(const sd_bus_error* error) { finish(read_error ? read_error(error) : nullptr); }
    void close_request() const;
};

struct portal_call {
    std::function<std::function<void()>(sd_bus_message*)> read;
    std::function<void()> result;
    sd_bus_slot* call = nullptr;

    portal_call() = default;
    portal_call(const portal_call&) = delete;
    portal_call& operator=(const portal_call&) = delete;
    ~portal_call() { sd_bus_slot_unref(call); }
};

struct portal_connection {
    sd_bus* bus = nullptr;
    std::vector<std::shared_ptr<portal_dialog>> dialogs;
    std::vector<std::shared_ptr<portal_call>> calls;
    std::deque<std::shared_ptr<portal_dialog>> finished;
    std::uint64_t next_token = 0;
    bool broken = false;

    portal_connection() = default;
    portal_connection(const portal_connection&) = delete;
    portal_connection& operator=(const portal_connection&) = delete;
    ~portal_connection() {
        finished.clear();
        dialogs.clear();
        calls.clear();
        sd_bus_flush_close_unref(bus);
    }

    std::shared_ptr<portal_dialog> find(const portal_dialog* dialog) const {
        const auto found = std::ranges::find_if(dialogs, [dialog](const auto& entry) { return entry.get() == dialog; });
        return found == dialogs.end() ? nullptr : *found;
    }
};

void portal_dialog::finish(std::function<void()> deliver) {
    if (std::exchange(finished, true)) {
        return;
    }

    result = std::move(deliver);

    if (!closed) {
        if (auto self = connection->find(this)) {
            connection->finished.push_back(std::move(self));
        }
    }
}

void portal_dialog::close_request() const {
    sd_bus_call_method_async(connection->bus, nullptr, portal_service, path.c_str(), request_interface, "Close", nullptr, nullptr, "");
}

class portal_request final : public file_dialog_request {
public:
    portal_request(std::shared_ptr<portal_connection> connection, std::shared_ptr<portal_dialog> dialog)
        : connection_(std::move(connection)), dialog_(std::move(dialog)) {}
    portal_request(const portal_request&) = delete;
    portal_request& operator=(const portal_request&) = delete;

    ~portal_request() override {
        dialog_->closed = true;
        dialog_->read_response = nullptr;
        dialog_->read_error = nullptr;
        dialog_->result = nullptr;
        dialog_->response = sd_bus_slot_unref(dialog_->response);

        if (!dialog_->finished && !dialog_->awaiting_reply && !connection_->broken) {
            dialog_->close_request();
        }
    }

private:
    std::shared_ptr<portal_connection> connection_;
    std::shared_ptr<portal_dialog> dialog_;
};

bool means_unavailable(const sd_bus_error* error) {
    if (!error) {
        return false;
    }

    for (const char* name : {SD_BUS_ERROR_SERVICE_UNKNOWN, SD_BUS_ERROR_NAME_HAS_NO_OWNER, SD_BUS_ERROR_UNKNOWN_METHOD, SD_BUS_ERROR_UNKNOWN_INTERFACE, SD_BUS_ERROR_UNKNOWN_OBJECT}) {
        if (sd_bus_error_has_name(error, name)) {
            return true;
        }
    }

    return false;
}

std::vector<std::filesystem::path> paths_from_uris(sd_bus_message* results, int& status) {
    std::vector<std::filesystem::path> paths;
    status = sd_bus_message_enter_container(results, 'a', "s");

    if (status < 0) {
        return paths;
    }

    const char* uri = nullptr;
    while ((status = sd_bus_message_read(results, "s", &uri)) > 0) {
        // The document portal provides local paths to files outside a sandbox.
        if (auto path = path_from_file_uri(uri)) {
            paths.push_back(*std::move(path));
        }
    }

    if (status >= 0) {
        status = sd_bus_message_exit_container(results);
    }

    return paths;
}

file_filter read_filter(sd_bus_message* message, int& status) {
    file_filter filter;
    const char* name = nullptr;
    status = sd_bus_message_enter_container(message, 'r', "sa(us)");

    if (status >= 0) {
        status = sd_bus_message_read(message, "s", &name);
    }

    if (status >= 0) {
        filter.name = name;
        status = sd_bus_message_enter_container(message, 'a', "(us)");
    }

    std::uint32_t type = 0;
    const char* pattern = nullptr;
    while (status >= 0 && (status = sd_bus_message_read(message, "(us)", &type, &pattern)) > 0) {
        (type == mime_type_filter ? filter.mime_types : filter.patterns).emplace_back(pattern);
    }

    if (status >= 0) {
        status = sd_bus_message_exit_container(message);
    }

    if (status >= 0) {
        status = sd_bus_message_exit_container(message);
    }

    return filter;
}

std::vector<std::pair<std::string, std::string>> read_choices(sd_bus_message* message, int& status) {
    std::vector<std::pair<std::string, std::string>> answers;
    status = sd_bus_message_enter_container(message, 'a', "(ss)");

    const char* id = nullptr;
    const char* value = nullptr;
    while (status >= 0 && (status = sd_bus_message_read(message, "(ss)", &id, &value)) > 0) {
        answers.emplace_back(id, value);
    }

    if (status >= 0) {
        status = sd_bus_message_exit_container(message);
    }

    return answers;
}

file_dialog_result read_response(sd_bus_message* message, const std::vector<file_filter>& filters, const std::vector<file_choice>& choices) {
    std::uint32_t code = 0;

    if (sd_bus_message_read(message, "u", &code) < 0) {
        return std::unexpected(file_dialog_error::failed);
    }

    if (code == response_cancelled) {
        return std::vector<std::filesystem::path>{};
    }

    if (code != response_success) {
        return std::unexpected(file_dialog_error::failed);
    }

    std::vector<std::filesystem::path> paths;
    std::optional<std::size_t> chosen;
    std::vector<std::pair<std::string, std::string>> answers;
    int status = sd_bus_message_enter_container(message, 'a', "{sv}");
    while (status >= 0 && (status = sd_bus_message_enter_container(message, 'e', "sv")) > 0) {
        const char* key = nullptr;
        status = sd_bus_message_read(message, "s", &key);

        if (status >= 0 && std::string_view(key) == "uris") {
            status = sd_bus_message_enter_container(message, 'v', "as");

            if (status >= 0) {
                paths = paths_from_uris(message, status);
            }

            if (status >= 0) {
                status = sd_bus_message_exit_container(message);
            }
        } else if (status >= 0 && std::string_view(key) == "current_filter") {
            status = sd_bus_message_enter_container(message, 'v', "(sa(us))");

            if (status >= 0) {
                const auto filter = read_filter(message, status);

                if (status >= 0) {
                    chosen = find_filter(filters, filter);
                }
            }

            if (status >= 0) {
                status = sd_bus_message_exit_container(message);
            }
        } else if (status >= 0 && std::string_view(key) == "choices") {
            status = sd_bus_message_enter_container(message, 'v', "a(ss)");

            if (status >= 0) {
                answers = read_choices(message, status);
            }

            if (status >= 0) {
                status = sd_bus_message_exit_container(message);
            }
        } else if (status >= 0) {
            status = sd_bus_message_skip(message, "v");
        }

        if (status >= 0) {
            status = sd_bus_message_exit_container(message);
        }
    }

    if (status < 0) {
        return std::unexpected(file_dialog_error::failed);
    }

    file_dialog_result result = std::move(paths);
    result.filter = chosen;
    result.choices = chosen_values(choices, answers);
    return result;
}

template <class Result, class Read, class Fail>
void expect_result(portal_dialog& dialog, std::function<void(Result)> on_result, Read read, Fail fail) {
    const auto deliver = [on_result = std::move(on_result)](Result value) -> std::function<void()> {
        return [on_result, value = std::move(value)] { on_result(value); };
    };
    dialog.read_response = [deliver, read = std::move(read)](sd_bus_message* message) { return deliver(read(message)); };
    dialog.read_error = [deliver, fail = std::move(fail)](const sd_bus_error* error) { return deliver(fail(means_unavailable(error))); };
}

int handle_response(sd_bus_message* message, void* data, sd_bus_error*) {
    auto& dialog = *static_cast<portal_dialog*>(data);
    dialog.finish(dialog.read_response ? dialog.read_response(message) : nullptr);
    return 0;
}

int subscribe(portal_dialog& dialog, const std::string& path) {
    dialog.path = path;
    dialog.response = sd_bus_slot_unref(dialog.response);
    // sd-bus matches a sender against the portal unique name.
    return sd_bus_match_signal_async(
        dialog.connection->bus, &dialog.response, nullptr, path.c_str(), request_interface, "Response", handle_response,
        nullptr, &dialog
    );
}

int handle_reply(sd_bus_message* reply, void* data, sd_bus_error*) {
    auto& dialog = *static_cast<portal_dialog*>(data);
    dialog.awaiting_reply = false;

    if (const sd_bus_error* error = sd_bus_message_get_error(reply)) {
        dialog.fail(error);
        return 0;
    }

    const char* path = nullptr;

    if (sd_bus_message_read(reply, "o", &path) < 0) {
        dialog.fail(nullptr);
        return 0;
    }

    if (dialog.closed) {
        dialog.path = path;
        dialog.close_request();
        return 0;
    }

    // Portals older than version 0.9 ignore the handle token, and name the request differently.
    if (dialog.path != path && subscribe(dialog, path) < 0) {
        dialog.fail(nullptr);
    }

    return 0;
}

template <class Append>
int append_option(sd_bus_message* message, const char* key, const char* signature, Append append_value) {
    int status = sd_bus_message_open_container(message, 'e', "sv");

    if (status >= 0) {
        status = sd_bus_message_append(message, "s", key);
    }

    if (status >= 0) {
        status = sd_bus_message_open_container(message, 'v', signature);
    }

    if (status >= 0) {
        status = append_value();
    }

    if (status >= 0) {
        status = sd_bus_message_close_container(message);
    }

    if (status >= 0) {
        status = sd_bus_message_close_container(message);
    }

    return status;
}

int append_string(sd_bus_message* message, const char* key, const std::string& value) {
    return append_option(message, key, "s", [&] { return sd_bus_message_append(message, "s", value.c_str()); });
}

int append_bool(sd_bus_message* message, const char* key, bool value) {
    return append_option(message, key, "b", [&] { return sd_bus_message_append(message, "b", static_cast<int>(value)); });
}

// The portal takes paths as null-terminated bytes.
int append_path(sd_bus_message* message, const char* key, const std::filesystem::path& value) {
    return append_option(message, key, "ay", [&] {
        return sd_bus_message_append_array(message, 'y', value.c_str(), value.native().size() + 1);
    });
}

int append_filter(sd_bus_message* message, const file_filter& filter) {
    int status = sd_bus_message_open_container(message, 'r', "sa(us)");

    if (status >= 0) {
        status = sd_bus_message_append(message, "s", filter.name.c_str());
    }

    if (status >= 0) {
        status = sd_bus_message_open_container(message, 'a', "(us)");
    }

    for (const auto& pattern : filter.patterns) {
        if (status >= 0) {
            status = sd_bus_message_append(message, "(us)", glob_filter, pattern.c_str());
        }
    }

    for (const auto& mime_type : filter.mime_types) {
        if (status >= 0) {
            status = sd_bus_message_append(message, "(us)", mime_type_filter, mime_type.c_str());
        }
    }

    if (status >= 0) {
        status = sd_bus_message_close_container(message);
    }

    if (status >= 0) {
        status = sd_bus_message_close_container(message);
    }

    return status;
}

int append_filters(sd_bus_message* message, const std::vector<file_filter>& filters) {
    return append_option(message, "filters", "a(sa(us))", [&] {
        int status = sd_bus_message_open_container(message, 'a', "(sa(us))");

        for (const auto& filter : filters) {
            if (status >= 0) {
                status = append_filter(message, filter);
            }
        }

        if (status >= 0) {
            status = sd_bus_message_close_container(message);
        }

        return status;
    });
}

int append_choice(sd_bus_message* message, const file_choice& choice) {
    int status = sd_bus_message_open_container(message, 'r', "ssa(ss)s");

    if (status >= 0) {
        status = sd_bus_message_append(message, "ss", choice.id.c_str(), choice.label.c_str());
    }

    if (status >= 0) {
        status = sd_bus_message_open_container(message, 'a', "(ss)");
    }

    for (const auto& option : choice.options) {
        if (status >= 0) {
            status = sd_bus_message_append(message, "(ss)", option.id.c_str(), option.label.c_str());
        }
    }

    if (status >= 0) {
        status = sd_bus_message_close_container(message);
    }

    if (status >= 0) {
        status = sd_bus_message_append(message, "s", choice.selected.c_str());
    }

    if (status >= 0) {
        status = sd_bus_message_close_container(message);
    }

    return status;
}

int append_choices(sd_bus_message* message, const std::vector<file_choice>& choices) {
    return append_option(message, "choices", "a(ssa(ss)s)", [&] {
        int status = sd_bus_message_open_container(message, 'a', "(ssa(ss)s)");

        for (const auto& choice : choices) {
            if (status >= 0) {
                status = append_choice(message, choice);
            }
        }

        if (status >= 0) {
            status = sd_bus_message_close_container(message);
        }

        return status;
    });
}

int append_options(sd_bus_message* message, const file_dialog_options& options, const std::string& token) {
    const bool saving = options.kind == file_dialog_kind::save_file;
    int status = sd_bus_message_open_container(message, 'a', "{sv}");

    if (status >= 0) {
        status = append_string(message, "handle_token", token);
    }

    if (status >= 0 && !options.accept_label.empty()) {
        status = append_string(message, "accept_label", options.accept_label);
    }

    if (status >= 0) {
        status = append_bool(message, "modal", options.modal);
    }

    if (status >= 0 && !saving) {
        status = append_bool(message, "multiple", options.multiple);
    }

    // Portal versions below 3 ignore the directory option and open files instead.
    if (status >= 0 && options.kind == file_dialog_kind::open_folder) {
        status = append_bool(message, "directory", true);
    }

    if (status >= 0 && !options.filters.empty()) {
        status = append_filters(message, options.filters);
    }

    if (status >= 0 && !options.choices.empty()) {
        status = append_choices(message, options.choices);
    }

    if (status >= 0 && saving && !options.name.empty()) {
        status = append_string(message, "current_name", options.name);
    }

    if (status >= 0 && saving && !options.file.empty()) {
        status = append_path(message, "current_file", options.file);
    }

    if (status >= 0 && !options.folder.empty()) {
        status = append_path(message, "current_folder", options.folder);
    }

    if (status >= 0) {
        status = sd_bus_message_close_container(message);
    }

    return status;
}

std::optional<std::string> request_path(sd_bus* bus, const std::string& token) {
    const char* unique_name = nullptr;

    if (sd_bus_get_unique_name(bus, &unique_name) < 0 || !unique_name || unique_name[0] != ':') {
        return std::nullopt;
    }

    std::string sender = unique_name + 1;
    std::ranges::replace(sender, '.', '_');
    return std::format("/org/freedesktop/portal/desktop/request/{}/{}", sender, token);
}

template <class Append>
int start(portal_dialog& dialog, const char* interface, const char* method, Append append_arguments) {
    sd_bus* bus = dialog.connection->bus;
    const auto token = std::format("aqr{}", ++dialog.connection->next_token);
    const auto path = request_path(bus, token);

    if (!path) {
        return -EIO;
    }

    // D-Bus processes calls in order. The response subscription must precede the request.
    if (const int status = subscribe(dialog, *path); status < 0) {
        return status;
    }

    sd_bus_message* message = nullptr;
    int status = sd_bus_message_new_method_call(bus, &message, portal_service, portal_path, interface, method);

    if (status >= 0) {
        status = append_arguments(message, token);
    }

    if (status >= 0) {
        status = sd_bus_call_async(bus, &dialog.call, message, handle_reply, &dialog, 0);
    }

    sd_bus_message_unref(message);

    if (status >= 0) {
        dialog.awaiting_reply = true;
    }

    return status;
}

int handle_call_reply(sd_bus_message* reply, void* data, sd_bus_error*) {
    auto& request = *static_cast<portal_call*>(data);
    request.result = request.read(reply);
    return 0;
}

pick_color_result read_color(sd_bus_message* message) {
    std::uint32_t code = 0;

    if (sd_bus_message_read(message, "u", &code) < 0) {
        return std::unexpected(pick_color_error::failed);
    }

    if (code == response_cancelled) {
        return std::optional<color>{};
    }

    if (code != response_success) {
        return std::unexpected(pick_color_error::failed);
    }

    std::optional<color> picked;
    int status = sd_bus_message_enter_container(message, 'a', "{sv}");
    while (status >= 0 && (status = sd_bus_message_enter_container(message, 'e', "sv")) > 0) {
        const char* key = nullptr;
        status = sd_bus_message_read(message, "s", &key);

        if (status >= 0 && std::string_view(key) == "color") {
            double red = 0;
            double green = 0;
            double blue = 0;
            status = sd_bus_message_enter_container(message, 'v', "(ddd)");

            if (status >= 0) {
                status = sd_bus_message_read(message, "(ddd)", &red, &green, &blue);
            }

            if (status >= 0) {
                status = sd_bus_message_exit_container(message);
            }

            if (status >= 0) {
                picked = color{static_cast<float>(red), static_cast<float>(green), static_cast<float>(blue), 1};
            }
        } else if (status >= 0) {
            status = sd_bus_message_skip(message, "v");
        }

        if (status >= 0) {
            status = sd_bus_message_exit_container(message);
        }
    }

    if (status < 0 || !picked) {
        return std::unexpected(pick_color_error::failed);
    }

    return picked;
}

bool offers_pick_color(sd_bus_message* reply) {
    if (!reply || sd_bus_message_get_error(reply)) {
        return false;
    }

    std::uint32_t version = 0;

    if (sd_bus_message_enter_container(reply, 'v', "u") < 0 || sd_bus_message_read(reply, "u", &version) < 0) {
        return false;
    }

    return version >= pick_color_version;
}

template <class Append>
int start(portal_call& request, sd_bus* bus, const char* method, const std::string& parent, Append append_target) {
    sd_bus_message* message = nullptr;
    int status = sd_bus_message_new_method_call(bus, &message, portal_service, portal_path, open_uri_interface, method);

    if (status >= 0) {
        status = sd_bus_message_append(message, "s", parent.c_str());
    }

    if (status >= 0) {
        status = append_target(message);
    }

    if (status >= 0) {
        status = sd_bus_message_open_container(message, 'a', "{sv}");
    }

    if (status >= 0) {
        status = sd_bus_message_close_container(message);
    }

    if (status >= 0) {
        status = sd_bus_call_async(bus, &request.call, message, handle_call_reply, &request, 0);
    }

    sd_bus_message_unref(message);
    return status;
}

// The portal can read file descriptors from outside a sandbox. O_PATH needs no permission to read
// the file.
int start_with_file(portal_call& request, sd_bus* bus, const char* method, const std::string& parent, const std::filesystem::path& path) {
    const int file = ::open(path.c_str(), O_PATH | O_CLOEXEC);

    if (file < 0) {
        return -errno;
    }

    // sd-bus duplicates the file descriptor.
    const int status = start(request, bus, method, parent, [&](sd_bus_message* message) { return sd_bus_message_append(message, "h", file); });
    ::close(file);
    return status;
}

std::string portal_parent(native_window_token parent) {
    const auto* window = window_token_access::backend(parent);
    return window ? window->portal_identifier() : std::string();
}

class portal_file_dialogs final : public file_dialog_backend {
public:
    explicit portal_file_dialogs(std::shared_ptr<portal_connection> connection) : connection_(std::move(connection)) {}
    portal_file_dialogs(const portal_file_dialogs&) = delete;
    portal_file_dialogs& operator=(const portal_file_dialogs&) = delete;

    std::optional<wait_source> source() const override {
        if (connection_->broken) {
            return std::nullopt;
        }

        const int fd = sd_bus_get_fd(connection_->bus);
        const int events = sd_bus_get_events(connection_->bus);

        if (fd < 0 || events < 0) {
            return std::nullopt;
        }

        return posix_wait_source{.fd = fd, .read = (events & POLLIN) != 0, .write = (events & POLLOUT) != 0};
    }

    std::optional<std::chrono::steady_clock::time_point> deadline() const override {
        if (!connection_->finished.empty() || std::ranges::any_of(connection_->calls, [](const auto& request) { return static_cast<bool>(request->result); })) {
            return std::chrono::steady_clock::now();
        }

        std::uint64_t timeout = 0;

        if (connection_->broken || sd_bus_get_timeout(connection_->bus, &timeout) < 0 ||
            timeout == std::numeric_limits<std::uint64_t>::max()) {
            return std::nullopt;
        }

        return std::chrono::steady_clock::time_point(std::chrono::microseconds(timeout));
    }

    void dispatch() override {
        if (!connection_->broken) {
            int status = 0;
            while ((status = sd_bus_process(connection_->bus, nullptr)) > 0) {
            }

            if (status < 0) {
                connection_->broken = true;

                for (const auto& dialog : connection_->dialogs) {
                    dialog->awaiting_reply = false;
                    dialog->fail(nullptr);
                }

                for (const auto& request : connection_->calls) {
                    if (!request->result) {
                        request->result = request->read(nullptr);
                    }
                }
            }
        }

        std::vector<std::shared_ptr<portal_call>> answered;
        std::erase_if(connection_->calls, [&](auto& request) {
            if (!request->result) {
                return false;
            }

            answered.push_back(std::move(request));
            return true;
        });

        for (const auto& request : answered) {
            request->result();
        }

        std::erase_if(connection_->dialogs, [](const auto& dialog) {
            return (dialog->finished || dialog->closed) && !dialog->awaiting_reply;
        });

        auto& finished = connection_->finished;
        while (!finished.empty()) {
            const auto dialog = std::move(finished.front());
            finished.pop_front();

            if (dialog->closed || !dialog->result) {
                continue;
            }

            const auto deliver = std::exchange(dialog->result, nullptr);
            deliver();
        }
    }

    std::unique_ptr<file_dialog_request> show(
        native_window_token window, file_dialog_options options, std::function<void(file_dialog_result)> on_result
    ) override {
        const auto parent = portal_parent(window);
        auto dialog = std::make_shared<portal_dialog>();
        dialog->connection = connection_.get();
        expect_result<file_dialog_result>(
            *dialog, std::move(on_result), [filters = options.filters, choices = options.choices](sd_bus_message* message) { return read_response(message, filters, choices); },
            [](bool unavailable) -> file_dialog_result { return std::unexpected(unavailable ? file_dialog_error::unavailable : file_dialog_error::failed); }
        );
        connection_->dialogs.push_back(dialog);
        const char* method = options.kind == file_dialog_kind::save_file ? "SaveFile" : "OpenFile";
        const auto append_arguments = [&](sd_bus_message* message, const std::string& token) {
            int status = sd_bus_message_append(message, "ss", parent.c_str(), options.title.c_str());

            if (status >= 0) {
                status = append_options(message, options, token);
            }

            return status;
        };

        if (connection_->broken || start(*dialog, file_chooser_interface, method, append_arguments) < 0) {
            dialog->fail(nullptr);
        }

        return std::make_unique<portal_request>(connection_, std::move(dialog));
    }

    void pick_color(native_window_token window, pick_color_options, std::function<void(pick_color_result)> on_result) override {
        const auto parent = portal_parent(window);
        auto dialog = std::make_shared<portal_dialog>();
        dialog->connection = connection_.get();
        expect_result<pick_color_result>(*dialog, std::move(on_result), read_color, [](bool unavailable) -> pick_color_result {
            return std::unexpected(unavailable ? pick_color_error::unavailable : pick_color_error::failed);
        });
        connection_->dialogs.push_back(dialog);
        const auto append_arguments = [&](sd_bus_message* message, const std::string& token) {
            int status = sd_bus_message_append(message, "s", parent.c_str());

            if (status >= 0) {
                status = sd_bus_message_open_container(message, 'a', "{sv}");
            }

            if (status >= 0) {
                status = append_string(message, "handle_token", token);
            }

            if (status >= 0) {
                status = sd_bus_message_close_container(message);
            }

            return status;
        };

        if (connection_->broken || start(*dialog, screenshot_interface, "PickColor", append_arguments) < 0) {
            dialog->fail(nullptr);
        }
    }

    void query_color_picking(std::function<void(bool)> on_result) override {
        auto request = std::make_shared<portal_call>();
        request->read = [on_result = std::move(on_result)](sd_bus_message* reply) -> std::function<void()> {
            return [on_result, offered = offers_pick_color(reply)] { on_result(offered); };
        };
        const int status = connection_->broken ? -EIO
                                               : sd_bus_call_method_async(
                                                     connection_->bus, &request->call, portal_service, portal_path, properties_interface, "Get",
                                                     handle_call_reply, request.get(), "ss", screenshot_interface, "version"
                                                 );

        if (status < 0) {
            request->result = request->read(nullptr);
        }

        connection_->calls.push_back(std::move(request));
    }

    void open_uri(native_window_token window, const std::string& uri, std::function<void(open_result)> on_result) override {
        const auto parent = portal_parent(window);
        send(std::move(on_result), [&](portal_call& request) {
            return start(request, connection_->bus, "OpenURI", parent, [&](sd_bus_message* message) { return sd_bus_message_append(message, "s", uri.c_str()); });
        });
    }

    void open_path(native_window_token window, const std::filesystem::path& path, std::function<void(open_result)> on_result) override {
        const auto parent = portal_parent(window);
        send(std::move(on_result), [&](portal_call& request) { return start_with_file(request, connection_->bus, "OpenFile", parent, path); });
    }

    // Portal versions below 3 reject OpenDirectory.
    void show_in_folder(native_window_token window, const std::filesystem::path& path, std::function<void(open_result)> on_result) override {
        const auto parent = portal_parent(window);
        send(std::move(on_result), [&](portal_call& request) { return start_with_file(request, connection_->bus, "OpenDirectory", parent, path); });
    }

    void retrieve_files(const std::string& key, std::function<void(std::vector<std::filesystem::path>)> on_files) override {
        auto request = std::make_shared<portal_call>();
        request->read = [on_files = std::move(on_files)](sd_bus_message* reply) -> std::function<void()> {
            std::vector<std::filesystem::path> paths;

            if (reply && !sd_bus_message_get_error(reply)) {
                paths = read_paths(reply);
            }

            return [on_files, paths = std::move(paths)] { on_files(paths); };
        };
        const int status = connection_->broken ? -EIO
                                               : sd_bus_call_method_async(
                                                     connection_->bus, &request->call, documents_service, documents_path, file_transfer_interface,
                                                     "RetrieveFiles", handle_call_reply, request.get(), "sa{sv}", key.c_str(), 0
                                                 );

        if (status < 0) {
            request->result = request->read(nullptr);
        }

        connection_->calls.push_back(std::move(request));
    }

private:
    static std::vector<std::filesystem::path> read_paths(sd_bus_message* reply) {
        std::vector<std::filesystem::path> paths;
        int status = sd_bus_message_enter_container(reply, 'a', "s");
        const char* path = nullptr;
        while (status >= 0 && (status = sd_bus_message_read(reply, "s", &path)) > 0) {
            paths.emplace_back(path);
        }

        return status < 0 ? std::vector<std::filesystem::path>{} : paths;
    }

    void send(std::function<void(open_result)> on_result, const auto& start_request) {
        auto request = std::make_shared<portal_call>();
        request->read = [on_result = std::move(on_result)](sd_bus_message* reply) -> std::function<void()> {
            open_result result;

            if (!reply) {
                result = std::unexpected(open_error::failed);
            } else if (const sd_bus_error* error = sd_bus_message_get_error(reply)) {
                result = std::unexpected(means_unavailable(error) ? open_error::unavailable : open_error::failed);
            }

            return [on_result, result] {
                if (on_result) {
                    on_result(result);
                }
            };
        };

        if (connection_->broken || start_request(*request) < 0) {
            request->result = request->read(nullptr);
        }

        connection_->calls.push_back(std::move(request));
    }

    std::shared_ptr<portal_connection> connection_;
};

std::expected<std::unique_ptr<file_dialog_backend>, std::string> connect_file_dialogs() {
    auto connection = std::make_shared<portal_connection>();

    if (const int status = sd_bus_open_user(&connection->bus); status < 0) {
        connection->bus = nullptr;
        return std::unexpected(std::format("Can't connect to the session bus: {}", std::generic_category().message(-status)));
    }

    return std::make_unique<portal_file_dialogs>(std::move(connection));
}

}
