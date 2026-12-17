export module aqr.gui:file_dialog;

import std;
import aqr.core;
import aqr.platform;

namespace aqr::detail {

struct modal_file_dialog {
    native_window_token parent;
    bool answered = false;
};
}

namespace aqr {

/**
    Handle destruction cancels the dialog without a callback. Modal dialogs block window input until
    completion or handle destruction.
*/
export class file_dialog {
public:
    /** Creates a handle with no open dialog. */
    file_dialog() = default;
    explicit file_dialog(std::unique_ptr<detail::file_dialog_request> request, std::shared_ptr<detail::modal_file_dialog> modal = {})
        : request_(std::move(request)), modal_(std::move(modal)) {}

    /** Closes the dialog without delivering its result and releases its modal input block. */
    void close() {
        request_.reset();
        modal_.reset();
    }

private:
    std::unique_ptr<detail::file_dialog_request> request_;
    std::shared_ptr<detail::modal_file_dialog> modal_;
};

}

namespace aqr::detail {

struct file_dialog_host {
    std::function<native_window_token()> parent;
    std::unique_ptr<file_dialog_backend> backend;
    bool connect_failed = false;
    std::optional<signal<bool>> color_picking;
    std::vector<std::weak_ptr<modal_file_dialog>> modal;
};

export file_dialog_host& file_dialogs() {
    thread_local file_dialog_host host;
    return host;
}

export class file_dialog_scope {
public:
    explicit file_dialog_scope(std::function<native_window_token()> parent) { file_dialogs().parent = std::move(parent); }
    ~file_dialog_scope() { file_dialogs() = {}; }
    file_dialog_scope(const file_dialog_scope&) = delete;
    file_dialog_scope& operator=(const file_dialog_scope&) = delete;
};

export class file_dialog_parent_scope {
public:
    explicit file_dialog_parent_scope(std::function<native_window_token()> parent)
        : previous_(std::exchange(file_dialogs().parent, std::move(parent))) {}
    ~file_dialog_parent_scope() { file_dialogs().parent = std::move(previous_); }
    file_dialog_parent_scope(const file_dialog_parent_scope&) = delete;
    file_dialog_parent_scope& operator=(const file_dialog_parent_scope&) = delete;

private:
    std::function<native_window_token()> previous_;
};

export void wait_for_file_dialogs(
    std::vector<wait_source>& sources, std::optional<std::chrono::steady_clock::time_point>& deadline
) {
    const auto& backend = file_dialogs().backend;

    if (!backend) {
        return;
    }

    if (const auto source = backend->source()) {
        sources.push_back(*source);
    }

    if (const auto due = backend->deadline(); due && (!deadline || *due < *deadline)) {
        deadline = due;
    }
}

export bool modal_file_dialog_over(const native_window_token& parent) {
    auto& shown = file_dialogs().modal;
    std::erase_if(shown, [](const auto& dialog) { return dialog.expired(); });

    return std::ranges::any_of(shown, [&parent](const auto& dialog) {
        const auto open = dialog.lock();
        return open && !open->answered && open->parent == parent;
    });
}

export void dispatch_file_dialogs() {
    if (const auto& backend = file_dialogs().backend) {
        backend->dispatch();
    }
}

file_dialog_backend* dialog_backend() {
    auto& host = file_dialogs();

    if (!host.parent) {
        return nullptr;
    }

    if (!host.backend && !host.connect_failed) {
        auto connected = connect_file_dialogs();

        if (connected) {
            host.backend = *std::move(connected);
        } else {
            host.connect_failed = true;
        }
    }

    return host.backend.get();
}

void send_to_desktop(std::function<void(open_result)> on_result, const auto& send) {
    if (!on_result) {
        on_result = [](open_result) {};
    }

    auto* backend = dialog_backend();

    if (!backend) {
        invoke_callback(on_result, std::unexpected(open_error::unavailable));
        return;
    }

    send(*backend, file_dialogs().parent(), [on_result = std::move(on_result)](open_result result) {
        invoke_callback(on_result, std::move(result));
    });
}

file_dialog show_file_dialog(file_dialog_options options, std::function<void(file_dialog_result)> on_result) {
    require(static_cast<bool>(on_result), "A file dialog needs a callback");
    auto* backend = dialog_backend();

    if (!backend) {
        invoke_callback(on_result, std::unexpected(file_dialog_error::unavailable));
        return {};
    }

    const auto parent = file_dialogs().parent();
    std::shared_ptr<modal_file_dialog> modal;

    if (options.modal) {
        modal = std::make_shared<modal_file_dialog>(parent);
        file_dialogs().modal.push_back(modal);
    }

    auto request = backend->show(parent, std::move(options), [answered = std::weak_ptr(modal), on_result = std::move(on_result)](file_dialog_result result) {
        if (const auto open = answered.lock()) {
            open->answered = true;
        }

        invoke_callback(on_result, std::move(result));
    });
    return file_dialog(std::move(request), std::move(modal));
}

}

namespace aqr {

/**
    Opens the desktop color picker and delivers the result on the UI thread.
    Unavailable services call back immediately, so the callback may run before this function returns.
*/
export void pick_color(pick_color_options options, std::function<void(pick_color_result)> on_result) {
    detail::require(static_cast<bool>(on_result), "Picking a color needs a callback");
    auto* backend = detail::dialog_backend();

    if (!backend) {
        detail::invoke_callback(on_result, std::unexpected(pick_color_error::unavailable));
        return;
    }

    backend->pick_color(detail::file_dialogs().parent(), std::move(options), [on_result = std::move(on_result)](pick_color_result result) {
        detail::invoke_callback(on_result, std::move(result));
    });
}

/**
    Returns whether the desktop service offers color picking. The first call asks the service, so it
    returns false until the answer arrives; effects and bound functions that call it then update.
*/
export bool can_pick_color() {
    auto& host = detail::file_dialogs();

    if (host.color_picking) {
        return (*host.color_picking)();
    }

    auto* backend = detail::dialog_backend();

    if (!backend) {
        return false;
    }

    host.color_picking.emplace(false);
    backend->query_color_picking([offered = *host.color_picking](bool supported) { offered.set(supported); });
    return (*host.color_picking)();
}

/** Opens a file chooser. Keep the returned handle alive until its result callback runs. */
export [[nodiscard]] file_dialog open_file(open_file_options options, std::function<void(file_dialog_result)> on_result) {
    return detail::show_file_dialog(detail::to_dialog_options(std::move(options)), std::move(on_result));
}

/** Opens a folder chooser. Keep the returned handle alive until its result callback runs. */
export [[nodiscard]] file_dialog open_folder(open_folder_options options, std::function<void(file_dialog_result)> on_result) {
    return detail::show_file_dialog(detail::to_dialog_options(std::move(options)), std::move(on_result));
}

/** Opens a save dialog. Keep the returned handle alive until its result callback runs. */
export [[nodiscard]] file_dialog save_file(save_file_options options, std::function<void(file_dialog_result)> on_result) {
    return detail::show_file_dialog(detail::to_dialog_options(std::move(options)), std::move(on_result));
}

namespace detail {

export file_dialog choose_file_paths(open_file_options options, bool folders, std::function<void(std::vector<std::filesystem::path>)> on_paths) {
    auto finish = [on_paths = std::move(on_paths)](file_dialog_result result) {
        on_paths(result ? *std::move(result) : std::vector<std::filesystem::path>{});
    };

    if (folders) {
        return open_folder({.multiple = options.multiple}, std::move(finish));
    }

    return open_file(std::move(options), std::move(finish));
}

}

/** Asks the desktop to open a URI and optionally reports the result on the UI thread. */
export void open_uri(const std::string& uri, std::function<void(open_result)> on_result = {}) {
    detail::send_to_desktop(std::move(on_result), [&](detail::file_dialog_backend& backend, native_window_token parent, auto done) {
        backend.open_uri(parent, uri, std::move(done));
    });
}

/** Asks the desktop to open a path in its default application for that type. */
export void open_path(const std::filesystem::path& path, std::function<void(open_result)> on_result = {}) {
    detail::send_to_desktop(std::move(on_result), [&](detail::file_dialog_backend& backend, native_window_token parent, auto done) {
        backend.open_path(parent, path, std::move(done));
    });
}

/** Asks the desktop to reveal a path in the file manager. */
export void show_in_folder(const std::filesystem::path& path, std::function<void(open_result)> on_result = {}) {
    detail::send_to_desktop(std::move(on_result), [&](detail::file_dialog_backend& backend, native_window_token parent, auto done) {
        backend.show_in_folder(parent, path, std::move(done));
    });
}

}
