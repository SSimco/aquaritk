export module aqr.gui:preferences;

import std;
import aqr.core;
import aqr.platform;

namespace aqr {

/** Reactive desktop appearance and input preferences exposed on the UI thread. */
export struct preferences {
    signal<color_scheme> scheme{color_scheme::no_preference};
    signal<bool> high_contrast{false};
    signal<bool> reduced_motion{false};
    signal<float> text_scale{1.0f};
    signal<std::optional<color>> accent{std::nullopt};
    signal<std::optional<system_font>> font{std::nullopt};
    signal<std::optional<system_palette>> palette{std::nullopt};
    signal<input_settings> input{input_settings{}};

    /** Returns whether the desktop explicitly prefers a dark appearance. */
    bool dark() const { return scheme() == color_scheme::dark; }
};

/** Returns the current UI thread's preferences. Read a signal inside an effect to track desktop changes. */
export const preferences& system_preferences() {
    thread_local const preferences values;
    return values;
}

}

namespace aqr::detail {

std::unique_ptr<settings_backend>& settings_connection() {
    thread_local std::unique_ptr<settings_backend> backend;
    return backend;
}

export void apply_settings(const system_settings& settings) {
    const auto& target = system_preferences();
    const auto update = [](const auto& source, const auto& value) {
        if (untracked(source) != value) {
            source.set(value);
        }
    };
    update(target.scheme, settings.scheme);
    update(target.high_contrast, settings.high_contrast);
    update(target.reduced_motion, settings.reduced_motion);
    update(target.text_scale, settings.text_scale);
    update(target.accent, settings.accent);
    update(target.font, settings.font);
    update(target.palette, settings.palette);
    update(target.input, settings.input);
    set_reduced_motion(settings.reduced_motion);
}

export class settings_scope {
public:
    settings_scope() {
        if (auto connected = connect_settings()) {
            settings_connection() = *std::move(connected);
            apply_settings(settings_connection()->current());
        }
    }
    ~settings_scope() { settings_connection().reset(); }
    settings_scope(const settings_scope&) = delete;
    settings_scope& operator=(const settings_scope&) = delete;
};

export void wait_for_settings(std::vector<wait_source>& sources, std::optional<std::chrono::steady_clock::time_point>& deadline) {
    const auto& backend = settings_connection();

    if (!backend) {
        return;
    }

    std::ranges::copy(backend->sources(), std::back_inserter(sources));

    if (const auto due = backend->deadline(); due && (!deadline || *due < *deadline)) {
        deadline = due;
    }
}

export void dispatch_settings() {
    if (const auto& backend = settings_connection()) {
        if (const auto changed = backend->dispatch()) {
            apply_settings(*changed);
        }
    }
}
}
