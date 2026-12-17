export module aqr.core:signal;

import std;
import :callback;
import :error;

namespace aqr {

export class effect;

/** Runs the effects pending on the calling thread, including effects queued by those updates. */
export void flush_updates();

thread_local effect* current_effect = nullptr;
thread_local effect* live_effects = nullptr;
thread_local std::vector<effect*> dirty_effects;
thread_local std::size_t flush_count = 0;
constexpr int max_runs_per_flush = 100;

namespace detail {

struct tracking_scope;
thread_local tracking_scope* current_tracking_scope = nullptr;

struct tracking_scope {
    explicit tracking_scope(effect* next)
        : previous(std::exchange(current_effect, next)), parent(std::exchange(current_tracking_scope, this)) {}
    ~tracking_scope() {
        current_effect = previous;
        current_tracking_scope = parent;
    }

    tracking_scope(const tracking_scope&) = delete;
    tracking_scope& operator=(const tracking_scope&) = delete;

    effect* previous;
    tracking_scope* parent;
};

// MSVC STL lacks P3379 support in C++23 mode.
template <class T>
constexpr bool comparable = std::equality_comparable<T>;

template <class T>
constexpr bool comparable<std::optional<T>> = comparable<T>;

template <class T, class E>
constexpr bool comparable<std::expected<T, E>> = comparable<T> && comparable<E>;

template <class E>
constexpr bool comparable<std::expected<void, E>> = comparable<E>;

}

/** Invokes `fn` without registering its signal reads as dependencies of the current effect. */
export template <std::invocable Func>
decltype(auto) untracked(Func&& fn) {
    detail::tracking_scope scope(nullptr);
    return detail::invoke_callback(std::forward<Func>(fn));
}

namespace detail {

template <class T>
std::string debug_text(const T& value) {
    if constexpr (std::convertible_to<const T&, std::string_view>) {
        return std::format("{:?}", std::string_view(value));
    } else {
        return std::format("{}", value);
    }
}

class signal_state_base {
public:
    signal_state_base() = default;
    signal_state_base(const signal_state_base&) = delete;
    signal_state_base& operator=(const signal_state_base&) = delete;

    void track();
    void notify();

    void set_debug_name(std::string name) { debug_name_ = std::make_unique<std::string>(std::move(name)); }
    std::string_view debug_name() const { return debug_name_ ? std::string_view(*debug_name_) : std::string_view(); }

    std::optional<std::string> debug_value() const { return format_value_ ? std::optional(format_value_(*this)) : std::nullopt; }

protected:
    ~signal_state_base();

    std::string (*format_value_)(const signal_state_base&) = nullptr;

private:
    friend class aqr::effect;

    std::vector<effect*> subscribers_;
    std::thread::id owner_ = std::this_thread::get_id();
    std::unique_ptr<std::string> debug_name_;
};

export struct signal_description {
    std::string name;
    std::optional<std::string> value;
};

export struct effect_access;
}

/**
    Runs a function immediately and tracks the signals it reads on each run.
    Subsequent runs wait for `flush_updates()`, so several writes can share one update.
*/
export class effect {
public:
    /** Runs and subscribes the callback immediately. Keep the effect alive to receive later updates. */
    explicit effect(std::function<void()> fn) : fn_(std::make_shared<std::function<void()>>(std::move(fn))) {
        link();
        run();
    }
    ~effect() {
        if (current_effect == this) {
            current_effect = nullptr;
        }

        for (auto* scope = detail::current_tracking_scope; scope; scope = scope->parent) {
            if (scope->previous == this) {
                scope->previous = nullptr;
            }
        }

        unlink();
        detach_sources();

        if (queued_) {
            std::ranges::replace(dirty_effects, this, nullptr);
        }
    }

    effect(const effect&) = delete;
    effect& operator=(const effect&) = delete;

private:
    friend class detail::signal_state_base;
    friend struct detail::effect_access;
    friend void flush_updates();

    void link() {
        live_next_ = std::exchange(live_effects, this);

        if (live_next_) {
            live_next_->live_previous_ = this;
        }
    }
    void unlink() {
        if (live_previous_) {
            live_previous_->live_next_ = live_next_;
        } else if (live_effects == this) {
            live_effects = live_next_;
        }

        if (live_next_) {
            live_next_->live_previous_ = live_previous_;
        }

        live_previous_ = live_next_ = nullptr;
    }

    void run() {
        ++run_count_;
        detach_sources();
        const auto fn = fn_;
        detail::tracking_scope scope(this);
        detail::invoke_callback(*fn);
    }
    void mark_dirty() {
        if (queued_) {
            return;
        }

        queued_ = true;
        dirty_effects.push_back(this);
    }
    void detach_sources() {
        for (auto* source : sources_) {
            std::erase(source->subscribers_, this);
        }

        sources_.clear();
    }

    std::shared_ptr<std::function<void()>> fn_;
    std::vector<detail::signal_state_base*> sources_;
    bool queued_ = false;
    std::size_t flush_ = 0;
    int runs_ = 0;
    std::size_t run_count_ = 0;
    const void* owner_ = nullptr;
    effect* live_previous_ = nullptr;
    effect* live_next_ = nullptr;
};

namespace detail {

export struct effect_access {
    static void for_each(const std::function<void(const effect&)>& visit) {
        for (const effect* shown = live_effects; shown; shown = shown->live_next_) {
            visit(*shown);
        }
    }

    static std::size_t run_count(const effect& value) { return value.run_count_; }
    static std::vector<signal_description> sources(const effect& value) {
        return value.sources_ | std::views::transform([](const signal_state_base* source) {
                   return signal_description{.name = std::string(source->debug_name()), .value = source->debug_value()};
               }) |
               std::ranges::to<std::vector>();
    }

    static const void* owner(const effect& value) { return value.owner_; }
    static void set_owner(effect& value, const void* owner) { value.owner_ = owner; }
};

}

/** A shared handle to a value on the UI thread. Copies read and write the same value. */
export template <class T>
class signal {
public:
    /** Creates shared state with the given initial value. */
    signal(T value) : state_(std::make_shared<state>(std::move(value))) {}

    /** Reads the current value and subscribes the active effect to future changes. */
    const T& operator()() const {
        state_->track();
        return state_->value;
    }

    /** Returns whether both handles refer to the same source, regardless of their values. */
    bool same_source(const signal& other) const { return state_ == other.state_; }

    /** Names the signal in the inspector. */
    const signal& name(std::string label) const {
        state_->set_debug_name(std::move(label));
        return *this;
    }

    /** Replaces the value and queues subscribers. Comparable values that compare equal leave the signal unchanged. */
    void set(T value) const {
        if constexpr (detail::comparable<T>) {
            if (value == state_->value) {
                return;
            }
        }

        state_->value = std::move(value);
        state_->notify();
    }

    /** Passes the value to `fn` by mutable reference and queues subscribers after `fn` returns. */
    template <std::invocable<T&> F>
    void update(F&& fn) const {
        detail::invoke_callback(std::forward<F>(fn), state_->value);
        state_->notify();
    }

    /** Adds to the signal's current value and queues updates when it changes. */
    const signal& operator+=(const T& delta) const {
        set(state_->value + delta);
        return *this;
    }

    /** Subtracts from the signal's current value and queues updates when it changes. */
    const signal& operator-=(const T& delta) const {
        set(state_->value - delta);
        return *this;
    }

private:
    struct state : detail::signal_state_base {
        explicit state(T initial) : value(std::move(initial)) {
            if constexpr (std::formattable<T, char>) {
                format_value_ = [](const detail::signal_state_base& base) { return detail::debug_text(static_cast<const state&>(base).value); };
            }
        }

        T value;
    };

    std::shared_ptr<state> state_;
};

/** A cached value derived from signals. The function runs immediately and reruns when its dependencies change. */
export template <class T>
class computed {
public:
    /** Computes and caches the first value immediately, tracking the signals the function reads. */
    template <std::invocable Func>
        requires std::convertible_to<std::invoke_result_t<Func&>, T>
    explicit computed(Func fn) {
        struct link {
            std::weak_ptr<state> target;
            std::optional<T> first;
        };
        const auto shared = std::make_shared<link>();
        auto source = std::make_unique<effect>([fn = std::move(fn), shared]() mutable {
            T next = std::invoke(fn);
            const auto target = shared->target.lock();

            if (!target) {
                shared->first.emplace(std::move(next));
                return;
            }

            if constexpr (detail::comparable<T>) {
                if (next == target->value) {
                    return;
                }
            }

            target->value = std::move(next);
            target->notify();
        });
        state_ = std::make_shared<state>(*std::move(shared->first));
        shared->first.reset();
        shared->target = state_;
        state_->source = std::move(source);
    }
    /** Reads the cached value and subscribes the active effect to changes in that value. */
    const T& operator()() const {
        state_->track();
        return state_->value;
    }

    /** Returns whether both handles share the same computation. */
    bool same_source(const computed& other) const { return state_ == other.state_; }

    /** Names the signal in the inspector. */
    const computed& name(std::string label) const {
        state_->set_debug_name(std::move(label));
        return *this;
    }

private:
    struct state : detail::signal_state_base {
        explicit state(T initial) : value(std::move(initial)) {
            if constexpr (std::formattable<T, char>) {
                format_value_ = [](const detail::signal_state_base& base) { return detail::debug_text(static_cast<const state&>(base).value); };
            }
        }

        T value;
        std::unique_ptr<effect> source;
    };

    std::shared_ptr<state> state_;
};

template <std::invocable Func>
computed(Func) -> computed<std::remove_cvref_t<std::invoke_result_t<Func&>>>;

/** A read-only handle backed by a callable that returns the value. */
export template <class T>
class read_only_signal {
public:
    /** Wraps a getter that returns the value or a reference to it. */
    template <class Get>
        requires std::convertible_to<std::invoke_result_t<Get&>, T>
    explicit read_only_signal(Get get) : source_(std::make_shared<source_model<Get>>(std::move(get))) {}

    /** Reads a copy of the current value through the getter. */
    T operator()() const { return source_->read(); }

private:
    struct source_base {
        virtual ~source_base() = default;
        virtual T read() = 0;
    };

    template <class Get>
    struct source_model final : source_base {
        explicit source_model(Get get) : get(std::move(get)) {}
        T read() override { return std::invoke(get); }
        Get get;
    };

    std::shared_ptr<source_base> source_;
};

/** Deduces the signal's value type from the getter's result type. */
export template <class Get>
read_only_signal(Get) -> read_only_signal<std::remove_cvref_t<std::invoke_result_t<Get&>>>;

/** A writable value source with a getter and setter. A custom setter can transform or reject a write. */
export template <class T>
class binding {
public:
    /** Reads and writes the existing signal. */
    binding(signal<T> source)
        : get_([source]() -> T { return source(); }), set_([source](T value) { source.set(std::move(value)); }), origin_(std::move(source)) {}

    /** Uses the supplied getter and setter for reads and writes. */
    template <std::invocable Get, std::invocable<T> Set>
        requires std::convertible_to<std::invoke_result_t<Get&>, T>
    binding(Get get, Set set) : get_(std::move(get)), set_(std::move(set)) {}

    /** Reads the current value through the bound getter. */
    T operator()() const { return detail::invoke_callback(get_); }

    /** Passes the proposed value to the bound setter. */
    void set(T value) const { detail::invoke_callback(set_, std::move(value)); }

    /** Returns whether the binding was made directly from the given signal. */
    bool same_source(const signal<T>& other) const { return origin_ && origin_->same_source(other); }

private:
    std::function<T()> get_;
    std::function<void(T)> set_;
    std::optional<signal<T>> origin_;
};

template <class Get, class Set>
binding(Get, Set) -> binding<std::remove_cvref_t<std::invoke_result_t<Get&>>>;

namespace detail {

signal_state_base::~signal_state_base() {
    require(owner_ == std::this_thread::get_id(), "A signal must be destroyed on the thread that made it.");

    for (effect* subscriber : subscribers_) {
        std::erase(subscriber->sources_, this);
    }
}

void signal_state_base::track() {
    if (!current_effect || std::ranges::contains(subscribers_, current_effect)) {
        return;
    }

    subscribers_.push_back(current_effect);
    current_effect->sources_.push_back(this);
}

void signal_state_base::notify() {
    require(owner_ == std::this_thread::get_id(), "Write signals only on the UI thread. Use a aqr::ui_writer from other threads.");

    for (effect* subscriber : subscribers_) {
        subscriber->mark_dirty();
    }
}

}

void flush_updates() {
    const std::size_t flush = ++flush_count;

    for (std::size_t i = 0; i < dirty_effects.size(); ++i) {
        effect* next = std::exchange(dirty_effects[i], nullptr);

        if (!next) {
            continue;
        }

        next->queued_ = false;

        if (std::exchange(next->flush_, flush) != flush) {
            next->runs_ = 0;
        }

        detail::require(
            ++next->runs_ <= max_runs_per_flush,
            "An effect ran 100 times in one flush_updates(). It probably writes a signal that it reads, directly or through other effects, with a new value each time."
        );
        next->run();
    }

    dirty_effects.clear();
}

}
