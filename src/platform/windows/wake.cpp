module;

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

module aqr.platform;

import std;

namespace aqr::detail {

struct wake_event::state {
    HANDLE event;

    ~state() { CloseHandle(event); }
};

wake_event::wake_event(std::unique_ptr<state> resource) : state_(std::move(resource)) {}
wake_event::wake_event(wake_event&& other) noexcept = default;
wake_event& wake_event::operator=(wake_event&& other) noexcept = default;
wake_event::~wake_event() = default;

std::expected<wake_event, std::string> wake_event::create() {
    // A manual-reset event remains signaled after a wait.
    HANDLE event = CreateEventW(nullptr, TRUE, FALSE, nullptr);

    if (!event) {
        return std::unexpected("Can't create an event: " + std::system_category().message(static_cast<int>(GetLastError())));
    }

    return wake_event(std::make_unique<state>(event));
}

wait_source wake_event::source() const {
    return win32_wait_source{.handle = state_ ? state_->event : nullptr};
}

void wake_event::notify() const {
    if (state_) {
        SetEvent(state_->event);
    }
}

void wake_event::clear() const {
    if (state_) {
        ResetEvent(state_->event);
    }
}

}
