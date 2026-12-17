#include <catch2/catch_test_macros.hpp>

#include <poll.h>

import std;
import aqr.platform;

bool readable(const aqr::wait_source& source, int timeout = 0) {
    const auto& native = std::get<aqr::posix_wait_source>(source);
    pollfd descriptor{.fd = native.fd, .events = POLLIN, .revents = 0};
    return poll(&descriptor, 1, timeout) > 0 && (descriptor.revents & POLLIN) != 0;
}

TEST_CASE("platform_unix.wake_event", "[display][backend]") {
    auto created = aqr::detail::wake_event::create();
    CHECK(created.has_value());

    if (!created) {
        return;
    }

    const auto source = created->source();
    CHECK(!readable(source));
    created->notify();
    created->notify();
    CHECK(readable(source));
    created->clear();
    CHECK(!readable(source));
    created->clear();
    created->notify();
    CHECK(readable(source));

    aqr::detail::wake_event moved = std::move(*created);
    CHECK(std::get<aqr::posix_wait_source>(moved.source()).fd == std::get<aqr::posix_wait_source>(source).fd);
    moved.clear();
    CHECK(!readable(source));

    auto replacement = aqr::detail::wake_event::create();
    CHECK(replacement.has_value());

    if (!replacement) {
        return;
    }

    *replacement = std::move(moved);
    replacement->notify();
    CHECK(readable(source));
    replacement->clear();

    std::latch start{1};
    std::jthread notifier([&] {
        start.wait();
        replacement->notify();
    });
    start.count_down();
    CHECK(readable(source, 5000));
    replacement->clear();
    CHECK(!readable(source));
}
