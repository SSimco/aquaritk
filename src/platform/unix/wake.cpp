module;

#include <errno.h>
#include <sys/eventfd.h>
#include <unistd.h>

module aqr.platform;

import std;

namespace aqr::detail {

struct wake_event::state {
    int fd;

    ~state() { close(fd); }
};

wake_event::wake_event(std::unique_ptr<state> resource) : state_(std::move(resource)) {}
wake_event::wake_event(wake_event&& other) noexcept = default;
wake_event& wake_event::operator=(wake_event&& other) noexcept = default;
wake_event::~wake_event() = default;

std::expected<wake_event, std::string> wake_event::create() {
    const int fd = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);

    if (fd < 0) {
        return std::unexpected("Can't create an eventfd: " + std::system_category().message(errno));
    }

    return wake_event(std::make_unique<state>(fd));
}

wait_source wake_event::source() const {
    return posix_wait_source{.fd = state_ ? state_->fd : -1};
}

void wake_event::notify() const {
    const std::uint64_t one = 1;
    // eventfd writes fail when the counter is full. A full counter remains readable.
    if (state_) {
        while (write(state_->fd, &one, sizeof one) < 0 && errno == EINTR) {
        }
    }
}

void wake_event::clear() const {
    std::uint64_t count = 0;
    if (state_) {
        while (read(state_->fd, &count, sizeof count) < 0 && errno == EINTR) {
        }
    }
}

}
