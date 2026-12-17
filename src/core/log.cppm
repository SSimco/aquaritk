export module aqr.core:log;

import std;
import :error;
import :environment;

namespace aqr {

/** Severity of a log message, ordered from the most verbose to the most severe. */
export enum class log_level : std::uint8_t {
    trace,
    debug,
    info,
    warning,
    error,
};

/** A dotted name for the source of a log message, such as `aqr.platform.x11`. */
export struct log_category {
    std::string_view name;
};

/** Describes one message for a log sink. The views are valid until the sink returns. */
export struct log_record {
    log_level level = log_level::info;
    std::string_view category;
    std::string_view message;
    std::source_location where;
    std::chrono::system_clock::time_point time;
    std::thread::id thread;
};

/**
    Receives every message that passes the filter. Calls are serialized, and may come from any thread.
    An exception from a sink terminates the program.
*/
export using log_sink = std::function<void(const log_record&)>;

/** A format string checked at compile time, with the location of the call that logs it. */
export template <class... Args>
struct log_format {
    /** Checks the format string against the argument types and captures the caller's source location. */
    template <class Text>
        requires std::convertible_to<const Text&, std::string_view>
    consteval log_format(const Text& text, std::source_location where = std::source_location::current())
        : text(text), where(where) {}

    std::format_string<Args...> text;
    std::source_location where;
};

}

namespace aqr::detail {

export struct log_rule {
    std::string pattern;
    int threshold = 0;

    bool operator==(const log_rule&) const = default;
};

export constexpr int log_threshold_off = static_cast<int>(log_level::error) + 1;
constexpr int default_log_threshold = static_cast<int>(log_level::warning);
constexpr log_category core_log{"aqr.core"};

std::string_view trim_log_text(std::string_view text) {
    const auto first = text.find_first_not_of(" \t");

    if (first == std::string_view::npos) {
        return {};
    }

    return text.substr(first, text.find_last_not_of(" \t") - first + 1);
}

std::optional<int> parse_log_threshold(std::string_view text) {
    constexpr std::array names = {"trace", "debug", "info", "warning", "error", "off"};

    for (std::size_t index = 0; index < names.size(); ++index) {
        if (text == names[index]) {
            return static_cast<int>(index);
        }
    }

    return std::nullopt;
}

bool valid_log_name(std::string_view name) {
    if (name.empty() || name.starts_with('.') || name.ends_with('.') || name.contains("..")) {
        return false;
    }

    return std::ranges::all_of(name, [](char c) {
        return std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '_' || c == '-';
    });
}

bool valid_log_pattern(std::string_view pattern) {
    if (pattern == "*") {
        return true;
    }

    if (pattern.ends_with(".*")) {
        pattern.remove_suffix(2);
    }

    return valid_log_name(pattern);
}

export bool log_pattern_matches(std::string_view pattern, std::string_view name) {
    if (pattern == "*") {
        return true;
    }

    if (pattern.ends_with(".*")) {
        pattern.remove_suffix(1);
        return name.size() > pattern.size() && name.starts_with(pattern);
    }

    return name.starts_with(pattern) && (name.size() == pattern.size() || name[pattern.size()] == '.');
}

export std::expected<std::vector<log_rule>, std::string> parse_log_rules(std::string_view text) {
    std::vector<log_rule> rules;

    while (!text.empty()) {
        const auto comma = text.find(',');
        const auto entry = trim_log_text(text.substr(0, comma));
        text = comma == std::string_view::npos ? std::string_view{} : text.substr(comma + 1);

        if (entry.empty()) {
            continue;
        }

        const auto separator = entry.find('=');
        const auto pattern = separator == std::string_view::npos ? "*" : trim_log_text(entry.substr(0, separator));
        const auto level = separator == std::string_view::npos ? entry : trim_log_text(entry.substr(separator + 1));

        if (!valid_log_pattern(pattern)) {
            return std::unexpected(std::format("Invalid log category pattern \"{}\"", pattern));
        }

        const auto threshold = parse_log_threshold(level);

        if (!threshold) {
            return std::unexpected(std::format("Invalid log level \"{}\"", level));
        }

        rules.push_back({std::string(pattern), *threshold});
    }

    return rules;
}

struct log_filter_state {
    std::shared_mutex mutex;
    std::vector<log_rule> application;
    std::vector<log_rule> environment;
};

struct log_output_state {
    std::mutex mutex;
    log_sink sink;
};

log_filter_state log_filter;
log_output_state log_output;
std::atomic<int> lowest_log_threshold = default_log_threshold;
std::once_flag log_environment_read;
std::string log_environment_error;
std::atomic<bool> log_environment_error_pending = false;
thread_local bool writing_log = false;

void update_lowest_log_threshold() {
    int lowest = default_log_threshold;

    for (const auto* rules : {&log_filter.application, &log_filter.environment}) {
        for (const auto& rule : *rules) {
            lowest = std::min(lowest, rule.threshold);
        }
    }

    lowest_log_threshold.store(lowest, std::memory_order_relaxed);
}

void read_log_environment() {
    std::call_once(log_environment_read, [] {
        const auto configured = detail::environment_variable("AQR_LOG");

        if (!configured) {
            return;
        }

        auto rules = parse_log_rules(*configured);

        if (!rules) {
            log_environment_error = std::move(rules).error();
            log_environment_error_pending.store(true);
            return;
        }

        const std::unique_lock lock(log_filter.mutex);
        log_filter.environment = *std::move(rules);
        update_lowest_log_threshold();
    });
}

int log_threshold(std::string_view name) {
    const std::shared_lock lock(log_filter.mutex);

    for (const auto* rules : {&log_filter.environment, &log_filter.application}) {
        for (const auto& rule : *rules | std::views::reverse) {
            if (log_pattern_matches(rule.pattern, name)) {
                return rule.threshold;
            }
        }
    }

    return default_log_threshold;
}

constexpr std::string_view log_level_name(log_level level) {
    constexpr std::array names = {"trace", "debug", "info", "warning", "error"};
    return names[static_cast<std::size_t>(level)];
}

void write_default_log(const log_record& record) {
    std::println(std::cerr, "{}: {}: {}", record.category, log_level_name(record.level), record.message);
}

void write_log(log_level level, std::string_view category, std::string_view message, std::source_location where) noexcept {
    const log_record record{
        .level = level,
        .category = category,
        .message = message,
        .where = where,
        .time = std::chrono::system_clock::now(),
        .thread = std::this_thread::get_id(),
    };

    if (writing_log) {
        write_default_log(record);
        return;
    }

    const std::lock_guard lock(log_output.mutex);
    writing_log = true;

    if (log_output.sink) {
        log_output.sink(record);
    } else {
        write_default_log(record);
    }

    writing_log = false;
}

export void reset_logging() {
    read_log_environment();
    log_sink previous;

    {
        const std::lock_guard lock(log_output.mutex);
        previous = std::exchange(log_output.sink, {});
    }

    const std::unique_lock lock(log_filter.mutex);
    log_filter.application.clear();
    log_filter.environment.clear();
    log_environment_error_pending.store(false);
    update_lowest_log_threshold();
}

}

namespace aqr {

/** Returns whether the active filter allows a message from `category` at `level`. */
export bool log_enabled(const log_category& category, log_level level) {
    detail::read_log_environment();

    if (detail::log_environment_error_pending.exchange(false)) {
        detail::write_log(
            log_level::warning,
            detail::core_log.name,
            std::format("Ignoring AQR_LOG: {}", detail::log_environment_error),
            std::source_location::current()
        );
    }

    const int value = static_cast<int>(level);

    if (value < detail::lowest_log_threshold.load(std::memory_order_relaxed)) {
        return false;
    }

    return value >= detail::log_threshold(category.name);
}

/**
    Replaces the application log filter.

    Rules are comma-separated, such as `aqr.platform=debug,aqr.gfx.*=off`.
    A name covers itself and its descendants. A dot followed by an asterisk limits the rule to descendants.
    A bare threshold applies to every category. Later rules take precedence, and `AQR_LOG` overrides these rules.
    A malformed rule returns an error and leaves the current filter in place.
*/
export std::expected<void, std::string> set_log_filter(std::string_view rules) {
    detail::read_log_environment();
    auto parsed = detail::parse_log_rules(rules);

    if (!parsed) {
        return std::unexpected(std::move(parsed).error());
    }

    const std::unique_lock lock(detail::log_filter.mutex);
    detail::log_filter.application = *std::move(parsed);
    detail::update_lowest_log_threshold();
    return {};
}

/** Sends messages to the sink instead of stderr. An empty sink restores stderr. */
export void set_log_sink(log_sink sink) {
    detail::require(!detail::writing_log, "A log sink can't replace the log sink");

    {
        const std::lock_guard lock(detail::log_output.mutex);
        std::swap(detail::log_output.sink, sink);
    }
}

/** Writes a formatted message if the category and level pass the filter. */
export template <class... Args>
void log_message(
    log_level level, const log_category& category, log_format<std::type_identity_t<Args>...> format, Args&&... args
) {
    if (log_enabled(category, level)) {
        detail::write_log(level, category.name, std::format(format.text, std::forward<Args>(args)...), format.where);
    }
}

/** Logs a message at trace level, if enabled. */
export template <class... Args>
void log_trace(const log_category& category, log_format<std::type_identity_t<Args>...> format, Args&&... args) {
    log_message(log_level::trace, category, format, std::forward<Args>(args)...);
}

/** Logs a message at debug level, if enabled. */
export template <class... Args>
void log_debug(const log_category& category, log_format<std::type_identity_t<Args>...> format, Args&&... args) {
    log_message(log_level::debug, category, format, std::forward<Args>(args)...);
}

/** Logs a message at info level, if enabled. */
export template <class... Args>
void log_info(const log_category& category, log_format<std::type_identity_t<Args>...> format, Args&&... args) {
    log_message(log_level::info, category, format, std::forward<Args>(args)...);
}

/** Logs a message at warning level, if enabled. */
export template <class... Args>
void log_warning(const log_category& category, log_format<std::type_identity_t<Args>...> format, Args&&... args) {
    log_message(log_level::warning, category, format, std::forward<Args>(args)...);
}

/** Logs a message at error level, if enabled. */
export template <class... Args>
void log_error(const log_category& category, log_format<std::type_identity_t<Args>...> format, Args&&... args) {
    log_message(log_level::error, category, format, std::forward<Args>(args)...);
}

}
