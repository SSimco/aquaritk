export module aqr.gui:application;

import std;
import aqr.core;
import aqr.platform;

namespace aqr {

namespace detail {

export bool& quit_requested() {
    static bool requested = false;
    return requested;
}

const signal<std::vector<monitor>>& monitors_source() {
    thread_local const signal<std::vector<monitor>> listed{std::vector<monitor>{}};
    return listed;
}

const signal<key_locks>& key_locks_source() {
    thread_local const signal<key_locks> locks{key_locks{}};
    return locks;
}

}

/**
    Returns the monitors of the aqr::run display, empty outside aqr::run or without backend support.
    Effects and bound functions that call it update when monitors change.
*/
export const std::vector<monitor>& monitors() {
    return detail::monitors_source()();
}

/**
    Returns the state of Caps Lock, Num Lock and Scroll Lock during aqr::run, for hints such as a
    Caps Lock warning on a password field. Effects and bound functions that call it update when a
    lock changes. All false outside aqr::run. Wayland and Windows see changes only while one
    of the application's windows has keyboard focus.
*/
export const key_locks& keyboard_locks() {
    return detail::key_locks_source()();
}

/** Ends `aqr::run` after the current update, closing its windows. */
export void quit() { detail::quit_requested() = true; }

}

namespace aqr::detail {

export class monitor_scope {
public:
    explicit monitor_scope(const native_display& display) : display_(display) {
        list();
        display_.on_monitors_changed([this] { list(); });
    }

    ~monitor_scope() {
        display_.on_monitors_changed({});
        monitors_source().set({});
    }

    monitor_scope(const monitor_scope&) = delete;
    monitor_scope& operator=(const monitor_scope&) = delete;

private:
    void list() const {
        if (auto listed = display_.monitors(); listed != untracked(monitors_source())) {
            monitors_source().set(std::move(listed));
        }
    }

    const native_display& display_;
};

export class key_locks_scope {
public:
    explicit key_locks_scope(const native_display& display) : display_(display) {
        read();
        display_.on_key_locks_changed([this] { read(); });
    }

    ~key_locks_scope() {
        display_.on_key_locks_changed({});
        key_locks_source().set({});
    }

    key_locks_scope(const key_locks_scope&) = delete;
    key_locks_scope& operator=(const key_locks_scope&) = delete;

private:
    void read() const { key_locks_source().set(display_.key_locks()); }

    const native_display& display_;
};

}
