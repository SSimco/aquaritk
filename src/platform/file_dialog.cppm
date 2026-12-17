export module aqr.platform:file_dialog;

import std;
import aqr.core;
import :window;
import :wait;

namespace aqr {

/** A named file type with filename patterns, MIME types, or both. */
export struct file_filter {
    std::string name;
    std::vector<std::string> patterns;
    std::vector<std::string> mime_types{};

    bool operator==(const file_filter&) const = default;
};

/** An option with an ID for the result and a label shown in the dialog. */
export struct file_choice_option {
    std::string id;
    std::string label;

    bool operator==(const file_choice_option&) const = default;
};

/** An extra dialog control. A choice without options is a checkbox with values "true" and "false". */
export struct file_choice {
    std::string id;
    std::string label;
    std::vector<file_choice_option> options;
    /** An option's id, or "true" or "false" for a checkbox. Empty lets the portal choose. */
    std::string selected;

    bool operator==(const file_choice&) const = default;
};

/** Options for choosing files, including filters and whether multiple files may be selected. */
export struct open_file_options {
    std::string title = "Open File";
    std::string accept_label{};
    std::vector<file_filter> filters{};
    std::filesystem::path folder{};
    std::vector<file_choice> choices{};
    bool multiple = false;
    bool modal = true;
};

/** Options for choosing folders, including whether multiple folders may be selected. */
export struct open_folder_options {
    std::string title = "Open Folder";
    std::string accept_label{};
    std::filesystem::path folder{};
    std::vector<file_choice> choices{};
    bool multiple = false;
    bool modal = true;
};

/** Options for a save dialog, including filters and the suggested folder, name, or file. */
export struct save_file_options {
    std::string title = "Save File";
    std::string accept_label{};
    std::vector<file_filter> filters{};
    std::filesystem::path folder{};
    /** The suggested basename, without a folder. */
    std::string name{};
    std::filesystem::path file{};
    std::vector<file_choice> choices{};
    bool modal = true;
};

/** Distinguishes an unavailable file chooser from a failed request. */
export enum class file_dialog_error {
    unavailable,
    failed,
};

/** File chooser paths and extra control values, or an error. Cancellation returns a successful result with no paths. */
export class file_dialog_result : public std::expected<std::vector<std::filesystem::path>, file_dialog_error> {
public:
    using std::expected<std::vector<std::filesystem::path>, file_dialog_error>::expected;

    std::optional<std::size_t> filter;
    /** Values follow option order. Unreported choices keep their selected values. */
    std::vector<std::string> choices;
};

/** Distinguishes an unavailable desktop open service from a failed request. */
export enum class open_error {
    unavailable,
    failed,
};

/** A result from asking the desktop to open an item. Success means the desktop accepts the request. */
export class open_result : public std::expected<void, open_error> {
public:
    /** Constructs a successful result. */
    open_result() = default;
    /** Constructs a failed result with the supplied desktop error. */
    open_result(std::unexpected<open_error> error) : std::expected<void, open_error>(std::move(error)) {}
    /** Adopts the status of an existing result. */
    open_result(std::expected<void, open_error> result) : std::expected<void, open_error>(std::move(result)) {}
};

/** Settings for `pick_color`. */
export struct pick_color_options {
    /** Names the picker for screen readers. Desktops that show their own picker ignore it. */
    std::string title = "Pick a color from the screen";
};

/** Distinguishes an unavailable desktop color picker from a failed request. */
export enum class pick_color_error {
    unavailable,
    failed,
};

/** The color selected by the desktop picker, or an error. A successful result has no color on cancellation. */
export class pick_color_result : public std::expected<std::optional<color>, pick_color_error> {
public:
    using std::expected<std::optional<color>, pick_color_error>::expected;
};

}

namespace aqr::detail {

export enum class file_dialog_kind {
    open_file,
    open_folder,
    save_file,
};

export struct file_dialog_options {
    file_dialog_kind kind = file_dialog_kind::open_file;
    std::string title{};
    std::string accept_label{};
    std::vector<file_filter> filters{};
    std::filesystem::path folder{};
    std::string name{};
    std::filesystem::path file{};
    std::vector<file_choice> choices{};
    bool multiple = false;
    bool modal = true;
};

export file_dialog_options to_dialog_options(open_file_options options) {
    return {
        .kind = file_dialog_kind::open_file,
        .title = std::move(options.title),
        .accept_label = std::move(options.accept_label),
        .filters = std::move(options.filters),
        .folder = std::move(options.folder),
        .name = {},
        .file = {},
        .choices = std::move(options.choices),
        .multiple = options.multiple,
        .modal = options.modal,
    };
}

export file_dialog_options to_dialog_options(open_folder_options options) {
    return {
        .kind = file_dialog_kind::open_folder,
        .title = std::move(options.title),
        .accept_label = std::move(options.accept_label),
        .filters = {},
        .folder = std::move(options.folder),
        .name = {},
        .file = {},
        .choices = std::move(options.choices),
        .multiple = options.multiple,
        .modal = options.modal,
    };
}

export file_dialog_options to_dialog_options(save_file_options options) {
    return {
        .kind = file_dialog_kind::save_file,
        .title = std::move(options.title),
        .accept_label = std::move(options.accept_label),
        .filters = std::move(options.filters),
        .folder = std::move(options.folder),
        .name = std::move(options.name),
        .file = std::move(options.file),
        .choices = std::move(options.choices),
        .multiple = false,
        .modal = options.modal,
    };
}

export class file_dialog_request {
public:
    virtual ~file_dialog_request() = default;
};

export class file_dialog_backend {
public:
    virtual ~file_dialog_backend() = default;

    virtual std::optional<wait_source> source() const = 0;
    virtual std::optional<std::chrono::steady_clock::time_point> deadline() const = 0;

    virtual void dispatch() = 0;

    // An invalid parent token requests an unparented dialog.
    virtual std::unique_ptr<file_dialog_request> show(
        native_window_token parent, file_dialog_options options, std::function<void(file_dialog_result)> on_result
    ) = 0;

    virtual void open_uri(native_window_token, const std::string&, std::function<void(open_result)> on_result) {
        on_result(std::unexpected(open_error::unavailable));
    }

    virtual void open_path(native_window_token, const std::filesystem::path&, std::function<void(open_result)> on_result) {
        on_result(std::unexpected(open_error::unavailable));
    }

    virtual void show_in_folder(native_window_token, const std::filesystem::path&, std::function<void(open_result)> on_result) {
        on_result(std::unexpected(open_error::unavailable));
    }

    virtual void pick_color(native_window_token, pick_color_options, std::function<void(pick_color_result)> on_result) {
        on_result(std::unexpected(pick_color_error::unavailable));
    }

    virtual void query_color_picking(std::function<void(bool)> on_result) { on_result(false); }

    // Outside a sandbox, a URI list names the original files while portal transfers can give copies.
    virtual void retrieve_files(const std::string&, std::function<void(std::vector<std::filesystem::path>)> on_files) {
        on_files({});
    }
};

export std::expected<std::unique_ptr<file_dialog_backend>, std::string> connect_file_dialogs();

export std::optional<std::filesystem::path> path_from_file_uri(std::string_view uri);

export std::vector<std::filesystem::path> paths_from_uri_list(std::string_view list);

export bool sandboxed() {
    static const bool inside = [] {
        std::error_code error;
        return std::filesystem::exists("/.flatpak-info", error);
    }();
    return inside;
}

// The portal can rebuild filter patterns before returning the chosen filter.
export std::optional<std::size_t> find_filter(const std::vector<file_filter>& filters, const file_filter& chosen);

export std::vector<std::string> chosen_values(const std::vector<file_choice>& choices, std::span<const std::pair<std::string, std::string>> answers);

std::optional<int> hex_digit(char digit) {
    if (digit >= '0' && digit <= '9') {
        return digit - '0';
    }

    if (digit >= 'a' && digit <= 'f') {
        return digit - 'a' + 10;
    }

    if (digit >= 'A' && digit <= 'F') {
        return digit - 'A' + 10;
    }

    return std::nullopt;
}

std::optional<std::filesystem::path> path_from_file_uri(std::string_view uri) {
    constexpr std::string_view scheme = "file://";

    if (!uri.starts_with(scheme)) {
        return std::nullopt;
    }

    uri.remove_prefix(scheme.size());
    const auto slash = uri.find('/');

    if (slash == std::string_view::npos) {
        return std::nullopt;
    }

    if (const auto host = uri.substr(0, slash); !host.empty() && host != "localhost") {
        return std::nullopt;
    }

    uri.remove_prefix(slash);

    std::string decoded;
    decoded.reserve(uri.size());

    for (std::size_t at = 0; at < uri.size(); ++at) {
        if (uri[at] != '%') {
            decoded += uri[at];
            continue;
        }

        if (at + 2 >= uri.size()) {
            return std::nullopt;
        }

        const auto high = hex_digit(uri[at + 1]);
        const auto low = hex_digit(uri[at + 2]);

        if (!high || !low) {
            return std::nullopt;
        }

        decoded += static_cast<char>(*high * 16 + *low);
        at += 2;
    }

    return std::filesystem::path(std::move(decoded));
}

std::vector<std::filesystem::path> paths_from_uri_list(std::string_view list) {
    std::vector<std::filesystem::path> paths;

    for (auto line : list | std::views::split('\n')) {
        std::string_view uri(line.begin(), line.end());

        if (uri.ends_with('\r')) {
            uri.remove_suffix(1);
        }

        if (uri.starts_with('#')) {
            continue;
        }

        if (auto path = path_from_file_uri(uri)) {
            paths.push_back(*std::move(path));
        }
    }

    return paths;
}

std::optional<std::size_t> find_filter(const std::vector<file_filter>& filters, const file_filter& chosen) {
    if (const auto same = std::ranges::find(filters, chosen); same != filters.end()) {
        return same - filters.begin();
    }

    if (const auto named = std::ranges::find(filters, chosen.name, &file_filter::name); named != filters.end()) {
        return named - filters.begin();
    }

    return std::nullopt;
}

std::vector<std::string> chosen_values(const std::vector<file_choice>& choices, std::span<const std::pair<std::string, std::string>> answers) {
    std::vector<std::string> values;
    values.reserve(choices.size());

    for (const auto& choice : choices) {
        const auto answer = std::ranges::find(answers, choice.id, &std::pair<std::string, std::string>::first);
        values.push_back(answer != answers.end() ? answer->second : choice.selected);
    }

    return values;
}

}
