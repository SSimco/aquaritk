export module aqr.core:scheduler;

import std;
import :callback;
import :function;
import :error;
import :signal;

namespace aqr::detail {

struct ui_queue {
    std::thread::id owner = std::this_thread::get_id();
    std::mutex mutex;
    std::vector<move_only_function<void()>> pending;
    bool closed = false;
    std::function<void()> wake;
};

thread_local std::shared_ptr<ui_queue> current_queue;

ui_queue& this_thread_queue() {
    if (!current_queue) {
        current_queue = std::make_shared<ui_queue>();
    }

    return *current_queue;
}

export bool run_posted() {
    auto& queue = this_thread_queue();
    std::vector<move_only_function<void()>> due;
    {
        std::scoped_lock lock(queue.mutex);
        due.swap(queue.pending);
    }
    std::size_t next = 0;
    struct requeue {
        ui_queue& queue;
        std::vector<move_only_function<void()>>& due;
        std::size_t& next;
        ~requeue() {
            if (next == due.size()) {
                return;
            }

            std::scoped_lock lock(queue.mutex);
            queue.pending.insert(
                queue.pending.begin(), std::make_move_iterator(due.begin() + static_cast<std::ptrdiff_t>(next)),
                std::make_move_iterator(due.end())
            );
        }
    } restore{queue, due, next};
    while (next < due.size()) {
        auto fn = std::move(due[next++]);
        invoke_callback(fn);
    }
    return !due.empty();
}

export void set_ui_wake(std::function<void()> wake) {
    auto& queue = this_thread_queue();
    std::scoped_lock lock(queue.mutex);
    queue.wake = std::move(wake);
}

export void close_ui_queue() {
    if (!current_queue) {
        return;
    }

    const auto queue = std::exchange(current_queue, nullptr);
    std::vector<move_only_function<void()>> dropped;
    std::scoped_lock lock(queue->mutex);
    queue->closed = true;
    queue->wake = nullptr;
    dropped.swap(queue->pending);
}

}

namespace aqr {

export template <class T>
class ui_writer;

/** A handle for posting work to the UI thread that created it. Use copies from any thread. */
export class ui_scheduler_handle {
public:
    /**
        Queues `fn` for execution on the UI thread. Returns false if the queue has closed.
        Use `ui_writer` for work that needs to keep a signal alive.
    */
    bool post(move_only_function<void()> fn) const {
        std::scoped_lock lock(queue_->mutex);

        if (queue_->closed) {
            return false;
        }

        queue_->pending.push_back(std::move(fn));

        if (queue_->wake) {
            queue_->wake();
        }

        return true;
    }

    /** Returns whether the caller is on the UI thread that created the scheduler. */
    bool on_ui_thread() const { return queue_->owner == std::this_thread::get_id(); }

    /** Creates a writer for `target`. Call this on the UI thread and pass the writer to background work. */
    template <class T>
    ui_writer<T> writer(const signal<T>& target) const;

private:
    friend ui_scheduler_handle ui_scheduler();

    explicit ui_scheduler_handle(std::shared_ptr<detail::ui_queue> queue) : queue_(std::move(queue)) {}

    std::shared_ptr<detail::ui_queue> queue_;
};

/** Gets the scheduler for this UI thread. Acquire it here before passing copies to background threads. */
export ui_scheduler_handle ui_scheduler() {
    detail::this_thread_queue();
    return ui_scheduler_handle(detail::current_queue);
}

/**
    Posts writes to a signal from any thread. Create the writer on the UI thread.
    Release background copies before the UI queue closes so the signal can be destroyed on its creating thread.
*/
export template <class T>
class ui_writer {
public:
    /** Queues a new value for the signal. Returns false when the UI queue has closed. */
    bool set(T value) const {
        return ui_.post([target = target_, value = std::move(value)]() mutable { target->set(std::move(value)); });
    }

    /**
        Queues a mutation to run with a mutable reference to the signal value on the UI thread.
        Returns false when the UI queue has closed.
    */
    template <std::invocable<T&> F>
    bool update(F fn) const {
        return ui_.post([target = target_, fn = std::move(fn)]() mutable { target->update(std::move(fn)); });
    }

private:
    friend class ui_scheduler_handle;

    ui_writer(ui_scheduler_handle ui, const signal<T>& target)
        : ui_(ui), target_(new signal<T>(target), [ui](signal<T>* copy) {
              if (ui.on_ui_thread()) {
                  delete copy;
                  return;
              }

              ui.post([copy] { delete copy; });
          }) {}

    ui_scheduler_handle ui_;
    std::shared_ptr<signal<T>> target_;
};

template <class T>
ui_writer<T> ui_scheduler_handle::writer(const signal<T>& target) const {
    detail::require(on_ui_thread(), "Make a ui_writer on the UI thread.");
    return ui_writer<T>(*this, target);
}

/**
    Owns background work. Destruction requests stop and waits for it to finish.
    The work must check its stop token frequently and must not throw.
*/
export class task {
public:
    /** Creates a task handle with no background work. */
    task() = default;

    /** Requests stop and waits for the work to finish. */
    void stop() { thread_ = {}; }

private:
    friend task start_task(move_only_function<void(std::stop_token)> work);

    std::jthread thread_;
};

/** Starts background work and passes it a stop token. Retain the returned task to keep the work running. */
export [[nodiscard]] task start_task(move_only_function<void(std::stop_token)> work) {
    task result;
    result.thread_ = std::jthread(std::move(work));
    return result;
}

/** Waits for the duration or a stop request. Returns false if stop has been requested. */
export bool sleep_for(std::chrono::steady_clock::duration duration, std::stop_token stop) {
    std::mutex mutex;
    std::condition_variable_any wakeup;
    std::unique_lock lock(mutex);
    wakeup.wait_for(lock, stop, duration, [] { return false; });
    return !stop.stop_requested();
}

}
