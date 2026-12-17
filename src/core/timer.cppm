export module aqr.core:timer;

import std;
import :callback;
import :error;

namespace aqr::detail {

export using timer_clock = std::chrono::steady_clock;

struct timer_entry {
    std::function<void()> fn;
    bool cancelled = false;
};

struct queued_timer {
    timer_clock::time_point deadline;
    std::uint64_t sequence = 0;
    std::shared_ptr<timer_entry> entry;

    bool operator>(const queued_timer& other) const {
        return deadline != other.deadline ? deadline > other.deadline : sequence > other.sequence;
    }
};

thread_local std::priority_queue<queued_timer, std::vector<queued_timer>, std::greater<>> timer_queue;
thread_local std::uint64_t timer_sequence = 0;
thread_local std::optional<timer_clock::time_point> running_time;

export class timer {
public:
    timer() = default;
    timer(timer_clock::time_point deadline, std::function<void()> fn)
        : entry_(std::make_shared<timer_entry>(std::move(fn))) {
        timer_queue.push({deadline, timer_sequence++, entry_});
    }
    ~timer() { cancel(); }

    timer(timer&& other) noexcept : entry_(std::move(other.entry_)) {}
    timer& operator=(timer&& other) noexcept {
        if (this != &other) {
            cancel();
            entry_ = std::move(other.entry_);
        }

        return *this;
    }

    timer(const timer&) = delete;
    timer& operator=(const timer&) = delete;

    bool active() const { return entry_ && !entry_->cancelled; }

    void cancel() {
        if (entry_) {
            entry_->cancelled = true;
        }

        entry_.reset();
    }

private:
    std::shared_ptr<timer_entry> entry_;
};

export std::optional<timer_clock::time_point> next_timer_deadline() {
    while (!timer_queue.empty() && timer_queue.top().entry->cancelled) {
        timer_queue.pop();
    }

    if (timer_queue.empty()) {
        return std::nullopt;
    }

    return timer_queue.top().deadline;
}

export bool run_timers(timer_clock::time_point now) {
    std::vector<std::shared_ptr<timer_entry>> due;
    while (!timer_queue.empty() && timer_queue.top().deadline <= now) {
        if (!timer_queue.top().entry->cancelled) {
            due.push_back(timer_queue.top().entry);
        }

        timer_queue.pop();
    }
    bool ran = false;
    const auto previous = std::exchange(running_time, now);
    struct restore_time {
        std::optional<timer_clock::time_point> previous;
        ~restore_time() { running_time = previous; }
    } restore{previous};

    for (const auto& entry : due) {
        if (entry->cancelled) {
            continue;
        }

        entry->cancelled = true;
        const auto fn = std::move(entry->fn);
        invoke_callback(fn);
        ran = true;
    }

    return ran;
}

export timer_clock::time_point timer_now() {
    return running_time.value_or(timer_clock::now());
}

}

namespace aqr {

/**
    A handle to a scheduled UI-thread callback. Keep a copy alive to keep the timer scheduled.
    Callbacks may write signals.
*/
export class timer {
public:
    timer() = default;

    /** Returns whether the timer has a pending callback. */
    bool running() const { return state_ && state_->pending.active(); }

    /** Releases this handle. The timer stops when its last handle is released. */
    void stop() { state_.reset(); }

private:
    struct state {
        std::function<void()> fn;
        detail::timer_clock::duration interval{};
        detail::timer_clock::time_point deadline;
        detail::timer pending;

        void schedule(const std::shared_ptr<state>& self) {
            pending = detail::timer(deadline, [weak = std::weak_ptr(self)] {
                const auto current = weak.lock();

                if (!current) {
                    return;
                }

                if (current->interval > detail::timer_clock::duration::zero()) {
                    current->advance(current);
                }

                const auto fn = current->fn;
                fn();
            });
        }

        void advance(const std::shared_ptr<state>& self) {
            const auto now = detail::timer_now();
            deadline += interval;

            if (deadline <= now) {
                deadline += interval * ((now - deadline) / interval + 1);
            }

            schedule(self);
        }
    };

    friend timer after(detail::timer_clock::duration delay, std::function<void()> fn);
    friend timer every(detail::timer_clock::duration interval, std::function<void()> fn);

    static timer start(detail::timer_clock::duration delay, detail::timer_clock::duration interval, std::function<void()> fn) {
        timer result;
        result.state_ = std::make_shared<state>();
        result.state_->fn = std::move(fn);
        result.state_->interval = interval;
        result.state_->deadline = detail::timer_now() + delay;
        result.state_->schedule(result.state_);
        return result;
    }

    std::shared_ptr<state> state_;
};

/** Schedules one callback after `delay`. Keep the returned handle until it fires. */
export [[nodiscard]] timer after(detail::timer_clock::duration delay, std::function<void()> fn) {
    return timer::start(delay, {}, std::move(fn));
}

/**
    Schedules a callback first after `interval` and then at that interval. The interval must be positive.
    When a tick runs late, missed ticks are skipped.
*/
export [[nodiscard]] timer every(detail::timer_clock::duration interval, std::function<void()> fn) {
    detail::require(interval > detail::timer_clock::duration::zero(), "A timer interval must be positive.");
    return timer::start(interval, interval, std::move(fn));
}

}
