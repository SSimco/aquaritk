module;

#include <poll.h>

#include "aqr_sd_bus.h"

module aqr.platform;

import std;
#if AQR_WITH_X11
import :x11;
#endif

namespace aqr::detail {

namespace {

constexpr const char* settings_service = "org.freedesktop.portal.Desktop";
constexpr const char* settings_path = "/org/freedesktop/portal/desktop";
constexpr const char* settings_interface = "org.freedesktop.portal.Settings";
constexpr std::string_view appearance = "org.freedesktop.appearance";
constexpr std::string_view gnome_interface = "org.gnome.desktop.interface";
constexpr std::string_view gnome_mouse = "org.gnome.desktop.peripherals.mouse";
// KDE's portal shares each group of kdeglobals as a namespace of its own.
constexpr std::string_view kde_globals = "org.kde.kdeglobals.";
constexpr std::string_view kde_globals_pattern = "org.kde.kdeglobals.*";
constexpr std::uint64_t read_timeout_microseconds = 500'000;

struct portal_values {
    system_settings settings;
    std::optional<bool> cursor_blink;
    // The portal blink interval includes visible and hidden phases.
    std::optional<std::chrono::milliseconds> blink_time;
    std::optional<std::chrono::milliseconds> blink_timeout;
    std::optional<std::chrono::milliseconds> double_click;
    std::optional<float> drag_threshold;
    bool font = false;
    kde_settings kde;

    system_settings resolved(const desktop_preferences& desktop) const {
        system_settings result = settings;
        const input_settings defaults;
        const bool blinks = cursor_blink.or_else([&] { return desktop.cursor_blink; }).value_or(true);
        const auto cycle = blink_time.or_else([&] { return desktop.cursor_blink_time; }).value_or(std::chrono::milliseconds(1000));
        result.input.caret_blink_interval = blinks ? cycle / 2 : std::chrono::milliseconds(0);
        result.input.caret_blink_timeout = blink_timeout.or_else([&] { return desktop.cursor_blink_timeout; }).value_or(defaults.caret_blink_timeout);
        result.input.double_click_interval = double_click.or_else([&] { return desktop.double_click; }).value_or(defaults.double_click_interval);
        result.input.drag_threshold = drag_threshold.or_else([&] { return desktop.drag_threshold; }).value_or(defaults.drag_threshold);

        if (!font) {
            result.font = desktop.font;
        }

        result.palette = kde_palette(kde);
        return result;
    }
};

int read_value(sd_bus_message* message, std::string_view space, std::string_view key, portal_values& into) {
    const char* contents = nullptr;
    int status = sd_bus_message_peek_type(message, nullptr, &contents);

    if (status < 0) {
        return status;
    }

    const std::string_view type = contents ? contents : "";
    status = sd_bus_message_enter_container(message, 'v', contents);

    if (status < 0) {
        return status;
    }

    if (type == "v") {
        // Some portals wrap the value in a second variant.
        status = read_value(message, space, key, into);
    } else if (type == "u" && space == appearance && (key == "color-scheme" || key == "contrast" || key == "reduced-motion")) {
        std::uint32_t value = 0;
        status = sd_bus_message_read(message, "u", &value);

        if (key == "color-scheme") {
            into.settings.scheme = value == 1 ? color_scheme::dark : value == 2 ? color_scheme::light
                                                                                : color_scheme::no_preference;
        } else if (key == "contrast") {
            into.settings.high_contrast = value == 1;
        } else {
            into.settings.reduced_motion = value == 1;
        }
    } else if (type == "d" && space == gnome_interface && key == "text-scaling-factor") {
        double value = 1;
        status = sd_bus_message_read(message, "d", &value);

        if (status >= 0 && std::isfinite(value) && value > 0) {
            into.settings.text_scale = static_cast<float>(value);
        }
    } else if (type == "(ddd)" && space == appearance && key == "accent-color") {
        double red = -1;
        double green = -1;
        double blue = -1;
        status = sd_bus_message_read(message, "(ddd)", &red, &green, &blue);
        // The portal uses values outside 0 to 1 for an absent accent color.
        const auto valid = [](double value) { return value >= 0 && value <= 1; };

        if (status >= 0) {
            into.settings.accent.reset();

            if (valid(red) && valid(green) && valid(blue)) {
                into.settings.accent = color{static_cast<float>(red), static_cast<float>(green), static_cast<float>(blue)};
            }
        }
    } else if (type == "s" && space == gnome_interface && key == "font-name") {
        const char* value = nullptr;
        status = sd_bus_message_read(message, "s", &value);

        if (status >= 0) {
            into.settings.font = parse_font_description(value ? value : "");
            into.font = true;
        }
    } else if (type == "b" && space == gnome_interface && key == "cursor-blink") {
        int value = 1;
        status = sd_bus_message_read(message, "b", &value);

        if (status >= 0) {
            into.cursor_blink = value != 0;
        }
    } else if (type == "i" && ((space == gnome_interface && (key == "cursor-blink-time" || key == "cursor-blink-timeout")) || (space == gnome_mouse && (key == "double-click" || key == "drag-threshold")))) {
        std::int32_t value = 0;
        status = sd_bus_message_read(message, "i", &value);

        if (status >= 0 && value > 0) {
            if (key == "cursor-blink-time") {
                into.blink_time = std::chrono::milliseconds(value);
            } else if (key == "cursor-blink-timeout") {
                into.blink_timeout = std::chrono::seconds(value);
            } else if (key == "double-click") {
                into.double_click = std::chrono::milliseconds(value);
            } else {
                into.drag_threshold = static_cast<float>(value);
            }
        }
    } else if (type == "s" && space.starts_with(kde_globals)) {
        const char* value = nullptr;
        status = sd_bus_message_read(message, "s", &value);

        if (status >= 0) {
            into.kde.insert_or_assign(std::pair{std::string(space.substr(kde_globals.size())), std::string(key)}, value ? value : "");
        }
    } else {
        status = sd_bus_message_skip(message, contents);
    }

    if (status >= 0) {
        status = sd_bus_message_exit_container(message);
    }

    return status;
}

int read_all(sd_bus_message* message, portal_values& into) {
    int status = sd_bus_message_enter_container(message, 'a', "{sa{sv}}");
    while (status >= 0 && (status = sd_bus_message_enter_container(message, 'e', "sa{sv}")) > 0) {
        const char* space = nullptr;
        status = sd_bus_message_read(message, "s", &space);

        if (status >= 0) {
            status = sd_bus_message_enter_container(message, 'a', "{sv}");
        }

        while (status >= 0 && (status = sd_bus_message_enter_container(message, 'e', "sv")) > 0) {
            const char* key = nullptr;
            status = sd_bus_message_read(message, "s", &key);

            if (status >= 0) {
                status = read_value(message, space, key, into);
            }

            if (status >= 0) {
                status = sd_bus_message_exit_container(message);
            }
        }

        if (status >= 0) {
            status = sd_bus_message_exit_container(message);
        }

        if (status >= 0) {
            status = sd_bus_message_exit_container(message);
        }
    }

    if (status >= 0) {
        status = sd_bus_message_exit_container(message);
    }

    return status;
}

class portal_settings final : public settings_backend {
public:
    explicit portal_settings(sd_bus* bus) : bus_(bus) {}
    portal_settings(const portal_settings&) = delete;
    portal_settings& operator=(const portal_settings&) = delete;
    ~portal_settings() override {
        sd_bus_slot_unref(refresh_);
        sd_bus_slot_unref(changes_);
        sd_bus_flush_close_unref(bus_);
    }

    void start() {
#if AQR_WITH_X11
        preferences_ = x11_preference_reader::connect();
        current_ = values_.resolved(desktop());
#endif
        sd_bus_match_signal_async(bus_, &changes_, settings_service, settings_path, settings_interface, "SettingChanged", handle_change, nullptr, this);
        sd_bus_message* call = nullptr;
        sd_bus_message* reply = nullptr;
        sd_bus_error error{};
        int status = sd_bus_message_new_method_call(bus_, &call, settings_service, settings_path, settings_interface, "ReadAll");

        if (status >= 0) {
            status = sd_bus_message_append(call, "as", 4, appearance.data(), gnome_interface.data(), gnome_mouse.data(), kde_globals_pattern.data());
        }

        if (status >= 0) {
            status = sd_bus_call(bus_, call, read_timeout_microseconds, &error, &reply);
        }

        if (status >= 0) {
            portal_values read = values_;

            if (read_all(reply, read) >= 0) {
                values_ = read;
                current_ = values_.resolved(desktop());
            }
        }

        sd_bus_error_free(&error);
        sd_bus_message_unref(reply);
        sd_bus_message_unref(call);
    }

    std::vector<wait_source> sources() const override {
        std::vector<wait_source> waiting;
#if AQR_WITH_X11
        if (preferences_) {
            waiting.push_back(preferences_->source());
        }
#endif
        const int fd = sd_bus_get_fd(bus_);
        const int events = sd_bus_get_events(bus_);

        if (!broken_ && fd >= 0 && events >= 0) {
            waiting.push_back(posix_wait_source{.fd = fd, .read = (events & POLLIN) != 0, .write = (events & POLLOUT) != 0});
        }

        return waiting;
    }

    std::optional<std::chrono::steady_clock::time_point> deadline() const override {
        std::uint64_t timeout = 0;

        if (broken_ || sd_bus_get_timeout(bus_, &timeout) < 0 || timeout == std::numeric_limits<std::uint64_t>::max()) {
            return std::nullopt;
        }

        return std::chrono::steady_clock::time_point(std::chrono::microseconds(timeout));
    }

    std::optional<system_settings> dispatch() override {
        const system_settings before = current_;

        if (!broken_) {
            int status = 0;
            while ((status = sd_bus_process(bus_, nullptr)) > 0) {
            }
            broken_ = status < 0;
        }
#if AQR_WITH_X11
        if (preferences_ && preferences_->dispatch() && !refresh_) {
            current_ = values_.resolved(desktop());
        }
#endif

        if (current_ == before) {
            return std::nullopt;
        }

        return current_;
    }

    const system_settings& current() const override { return current_; }

private:
    static int handle_change(sd_bus_message* message, void* data, sd_bus_error*) {
        auto& self = *static_cast<portal_settings*>(data);
        const char* space = nullptr;
        const char* key = nullptr;

        if (sd_bus_message_read(message, "ss", &space, &key) < 0) {
            return 0;
        }

        portal_values next = self.values_;

        if (read_value(message, space, key, next) < 0) {
            return 0;
        }

        self.values_ = std::move(next);
        const std::string_view changed = space;

        // KDE reports color scheme changes without palette colors.
        if (!self.values_.kde.empty() && (changed == appearance || changed.starts_with(kde_globals))) {
            self.refresh_palette();
        } else if (!self.refresh_) {
            self.current_ = self.values_.resolved(self.desktop());
        }

        return 0;
    }

    void refresh_palette() {
        if (refresh_) {
            refresh_again_ = true;
            return;
        }

        sd_bus_message* call = nullptr;
        int status = sd_bus_message_new_method_call(bus_, &call, settings_service, settings_path, settings_interface, "ReadAll");

        if (status >= 0) {
            status = sd_bus_message_append(call, "as", 1, kde_globals_pattern.data());
        }

        if (status >= 0) {
            status = sd_bus_call_async(bus_, &refresh_, call, handle_refresh, this, read_timeout_microseconds);
        }

        sd_bus_message_unref(call);

        if (status < 0) {
            current_ = values_.resolved(desktop());
        }
    }

    static int handle_refresh(sd_bus_message* reply, void* data, sd_bus_error*) {
        auto& self = *static_cast<portal_settings*>(data);
        self.refresh_ = sd_bus_slot_unref(self.refresh_);

        if (!sd_bus_message_is_method_error(reply, nullptr)) {
            portal_values next = self.values_;
            next.kde.clear();

            if (read_all(reply, next) >= 0) {
                self.values_ = std::move(next);
            }
        }

        if (std::exchange(self.refresh_again_, false)) {
            self.refresh_palette();
        }

        if (!self.refresh_) {
            self.current_ = self.values_.resolved(self.desktop());
        }

        return 0;
    }

    desktop_preferences desktop() const {
#if AQR_WITH_X11
        if (preferences_) {
            return preferences_->current();
        }
#endif
        return {};
    }

#if AQR_WITH_X11
    std::unique_ptr<x11_preference_reader> preferences_;
#endif
    sd_bus* bus_ = nullptr;
    sd_bus_slot* changes_ = nullptr;
    sd_bus_slot* refresh_ = nullptr;
    bool refresh_again_ = false;
    portal_values values_;
    system_settings current_;
    bool broken_ = false;
};

}

std::expected<std::unique_ptr<settings_backend>, std::string> connect_settings() {
    sd_bus* bus = nullptr;

    if (const int status = sd_bus_open_user(&bus); status < 0) {
        return std::unexpected(std::format("Can't connect to the session bus: {}", std::generic_category().message(-status)));
    }

    auto backend = std::make_unique<portal_settings>(bus);
    backend->start();
    return backend;
}

}
