export module aqr.platform:event_source;

import std;
import aqr.core;
import :wait;

namespace aqr {

/** Connects another library's event loop, such as GLib's, to the UI thread's loop. */
export class event_source {
public:
    virtual ~event_source() = default;

    /**
        Runs before the loop waits. Adds descriptors and can bring the deadline forward.
        A deadline in the past makes the loop poll without a wait.
    */
    virtual void prepare(std::vector<wait_source>& sources, std::optional<std::chrono::steady_clock::time_point>& deadline) = 0;
    /**
        Runs after every wait or loop pass, whether or not a source is ready.
        Check source readiness here. The loop does not report which sources are ready.
    */
    virtual void dispatch() = 0;
};

namespace detail {

std::vector<event_source*>& event_sources() {
    thread_local std::vector<event_source*> registered;
    return registered;
}
}

/** Keeps an event source registered with the UI thread's loop until destroyed. */
export class event_source_registration {
public:
    /** Creates a handle that owns no registration. */
    event_source_registration() = default;
    /** Transfers the registration without removing it from the event loop. */
    event_source_registration(event_source_registration&& other) noexcept : source_(std::exchange(other.source_, nullptr)) {}

    event_source_registration& operator=(event_source_registration&& other) noexcept {
        if (this != &other) {
            reset();
            source_ = std::exchange(other.source_, nullptr);
        }

        return *this;
    }

    ~event_source_registration() { reset(); }

    /** Removes the source from the UI thread's event loop. Call on the thread that registered it. */
    void reset() {
        if (source_) {
            std::erase(detail::event_sources(), std::exchange(source_, nullptr));
        }
    }

private:
    friend event_source_registration add_event_source(event_source& source);

    explicit event_source_registration(event_source* source) : source_(source) {}

    event_source* source_ = nullptr;
};

/** Registers the source on the UI thread. The source must outlive its registration. */
export [[nodiscard]] event_source_registration add_event_source(event_source& source) {
    auto& registered = detail::event_sources();
    detail::require(std::ranges::find(registered, &source) == registered.end(), "An event source can only be registered once.");
    registered.push_back(&source);
    return event_source_registration(&source);
}

namespace detail {

export void prepare_event_sources(std::vector<wait_source>& sources, std::optional<std::chrono::steady_clock::time_point>& deadline) {
    for (event_source* source : std::vector(event_sources())) {
        if (std::ranges::contains(event_sources(), source)) {
            source->prepare(sources, deadline);
        }
    }
}

export void dispatch_event_sources() {
    for (event_source* source : std::vector(event_sources())) {
        if (std::ranges::contains(event_sources(), source)) {
            source->dispatch();
        }
    }
}

}

}
