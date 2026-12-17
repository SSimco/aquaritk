export module aqr.core:animation;

import std;
import :callback;
import :geometry;
import :color;
import :signal;

namespace aqr {

/**
    Supplies the numeric components used to interpolate an animated value and reconstructs the value from those components.
*/
export template <class T>
struct animation_traits;

template <>
struct animation_traits<float> {
    static constexpr std::size_t size = 1;
    static std::array<float, 1> to_components(float value) { return {value}; }
    static float from_components(const std::array<float, 1>& parts) { return parts[0]; }
};

template <>
struct animation_traits<point> {
    static constexpr std::size_t size = 2;
    static std::array<float, 2> to_components(point value) { return {value.x, value.y}; }
    static point from_components(const std::array<float, 2>& parts) { return {parts[0], parts[1]}; }
};

template <>
struct animation_traits<size> {
    static constexpr std::size_t size = 2;
    static std::array<float, 2> to_components(aqr::size value) { return {value.width, value.height}; }
    static aqr::size from_components(const std::array<float, 2>& parts) { return {parts[0], parts[1]}; }
};

template <>
struct animation_traits<color> {
    static constexpr std::size_t size = 4;
    static std::array<float, 4> to_components(color value) { return {value.r, value.g, value.b, value.a}; }
    static color from_components(const std::array<float, 4>& parts) {
        const auto unit = [](float value) { return std::clamp(value, 0.0f, 1.0f); };
        return {unit(parts[0]), unit(parts[1]), unit(parts[2]), unit(parts[3])};
    }
};

/** A type that can be decomposed into a fixed array of floats and reconstructed through `animation_traits`. */
export template <class T>
concept animatable = requires(const T& value, const std::array<float, animation_traits<T>::size>& parts) {
    { animation_traits<T>::to_components(value) } -> std::same_as<std::array<float, animation_traits<T>::size>>;
    { animation_traits<T>::from_components(parts) } -> std::same_as<T>;
};

/** An easing curve with implicit endpoints at (0, 0) and (1, 1). Members specify the two control points. */
export struct cubic_bezier {
    float x1 = 0;
    float y1 = 0;
    float x2 = 1;
    float y2 = 1;

    /** Maps input progress to eased progress along the curve. */
    float operator()(float progress) const;

    bool operator==(const cubic_bezier&) const = default;
};

/** Easing at a constant rate. */
export inline constexpr cubic_bezier linear{0, 0, 1, 1};
/** Starts a tween slowly and speeds up. */
export inline constexpr cubic_bezier ease_in{0.42f, 0, 1, 1};
/** Slows a tween toward its end. */
export inline constexpr cubic_bezier ease_out{0, 0, 0.58f, 1};
/** Starts and ends a tween slowly. */
export inline constexpr cubic_bezier ease_in_out{0.42f, 0, 0.58f, 1};

/**
    A tween curve supports value comparison for cubic Béziers and address comparison for plain
    functions. Other functions compare by identity.
*/
export class easing {
public:
    /** Uses a cubic Bézier curve to map tween progress. */
    constexpr easing(cubic_bezier curve = ease_in_out) : shape_(curve) {}

    /** Uses a callable that maps input progress to eased progress. */
    template <class Function>
        requires std::is_invocable_r_v<float, const Function&, float> && (!std::same_as<std::decay_t<Function>, cubic_bezier>) &&
                 (!std::same_as<std::decay_t<Function>, easing>)
    easing(Function function) {
        if constexpr (std::is_convertible_v<Function, float (*)(float)>) {
            shape_ = static_cast<float (*)(float)>(function);
        } else {
            shape_ = std::make_shared<const std::function<float(float)>>(std::move(function));
        }
    }

    /** Evaluates the easing curve for the given input progress. */
    float operator()(float progress) const {
        return std::visit(
            [progress]<class Shape>(const Shape& shape) noexcept {
                if constexpr (std::same_as<Shape, std::shared_ptr<const std::function<float(float)>>>) {
                    return (*shape)(progress);
                } else {
                    return shape(progress);
                }
            },
            shape_
        );
    }

    /** Returns the Bézier control points, or an empty result for a function. */
    std::optional<cubic_bezier> bezier() const {
        const auto* curve = std::get_if<cubic_bezier>(&shape_);
        return curve ? std::optional(*curve) : std::nullopt;
    }

    bool operator==(const easing&) const = default;

private:
    std::variant<cubic_bezier, float (*)(float), std::shared_ptr<const std::function<float(float)>>> shape_;
};

/** A timed animation whose easing curve maps elapsed time to interpolation progress. */
export struct tween {
    std::chrono::duration<float> duration = std::chrono::milliseconds(250);
    easing curve = ease_in_out;

    bool operator==(const tween&) const = default;
};

/** A spring's `response` is its undamped period. A `damping_ratio` below one permits overshoot. */
export struct spring {
    std::chrono::duration<float> response = std::chrono::milliseconds(400);
    float damping_ratio = 0.85f;

    bool operator==(const spring&) const = default;
};

/** Chooses timed tweening or spring motion for an animation. */
export using motion = std::variant<tween, spring>;

namespace detail {

class animation_state_base : public std::enable_shared_from_this<animation_state_base> {
public:
    virtual ~animation_state_base() = default;

    virtual bool advance(std::chrono::steady_clock::time_point now) = 0;
    virtual void finish() = 0;

    bool running = false;
    bool registered = false;
    std::vector<std::function<void()>> on_done;
};

thread_local std::vector<std::weak_ptr<animation_state_base>> active_animations;
thread_local bool reduced_motion = false;

export void set_reduced_motion(bool reduce) { reduced_motion = reduce; }

void register_animation(std::weak_ptr<animation_state_base> animation);

struct animated_access;

std::pair<float, float> spring_at(const spring& shape, float displacement, float velocity, float t);

}

/** Calls a function on each animation frame while running. The function returns whether to keep running. */
export class ticker {
public:
    /** Creates a ticker. Call `start()` to begin receiving frame timestamps. */
    explicit ticker(std::function<bool(std::chrono::steady_clock::time_point)> on_frame)
        : state_(std::make_shared<state>(std::move(on_frame))) {}

    /** Starts frame callbacks when the system's reduced-motion preference is off. */
    void start() const;
    /** Stops delivering frame callbacks until the ticker starts again. */
    void stop() const { state_->running = false; }
    /** Returns whether the ticker is running. */
    bool running() const { return state_->running; }

private:
    struct state final : detail::animation_state_base {
        explicit state(std::function<bool(std::chrono::steady_clock::time_point)> on_frame) : on_frame(std::move(on_frame)) {}

        std::function<bool(std::chrono::steady_clock::time_point)> on_frame;

        bool advance(std::chrono::steady_clock::time_point now) override { return detail::invoke_callback(on_frame, now); }
        void finish() override {}
    };

    std::shared_ptr<state> state_;
};

/** Advances animations and tickers on the calling thread. Returns whether they still need frames. */
export bool advance_animations(std::chrono::steady_clock::time_point now);

/** Returns whether animations or tickers on the calling thread need another frame. */
export bool animations_running();

/** Creates a reactive value that follows `source` using the selected motion. */
export template <class Source>
auto animate(Source source, motion how = tween{});

/**
    A reactive value that moves towards a target. Copies share the animation.
    Destruction of the last copy stops it.
*/
export template <animatable T>
class animated {
public:
    /** Creates an animation with the given current and target value. */
    animated(T value) : state_(std::make_shared<state>(std::move(value))) {}

    /** Reads the current interpolated value and tracks it as a signal dependency. */
    const T& operator()() const { return state_->value(); }

    /** Returns whether both handles share the same animation. */
    bool same_source(const animated& other) const { return state_ == other.state_; }

    /** Returns the intended end value, which may differ from the current value. */
    T target() const { return traits::from_components(state_->target); }
    /** Returns whether the value is still moving towards its target. */
    bool animating() const { return state_->running; }

    /** Sets the value immediately and cancels any motion or completion callback. */
    void set(T value) const {
        auto& current = *state_;
        current.current = traits::to_components(value);
        current.target = current.current;
        current.velocity = {};
        current.running = false;
        current.on_done.clear();
        current.value.set(std::move(value));
    }

    /**
        Moves toward `target` and calls `on_done` on completion.
        Interrupted springs keep their velocity. A new target or `set()` cancels `on_done`.
    */
    void animate_to(T target, motion how = tween{}, std::function<void()> on_done = {}) const {
        state_->animate_to(std::move(target), std::move(how), std::move(on_done));
    }

private:
    // GCC loses friend function templates when the class has instances in different modules.
    friend struct detail::animated_access;

    using traits = animation_traits<T>;
    using parts = std::array<float, traits::size>;

    struct state final : detail::animation_state_base {
        explicit state(T initial)
            : value(initial), current(traits::to_components(initial)), target(current) {}

        signal<T> value;
        parts current;
        parts target;
        parts velocity{};
        parts from{};
        parts start_velocity{};
        motion how;
        std::optional<std::chrono::steady_clock::time_point> start;
        std::optional<effect> follow;

        void animate_to(T goal, motion next_how, std::function<void()> done) {
            const parts next = traits::to_components(goal);

            if (next == (running ? target : current)) {
                if (!done) {
                    return;
                }

                if (running) {
                    on_done.push_back(std::move(done));
                } else {
                    detail::invoke_callback(done);
                }

                return;
            }

            on_done.clear();

            if (done) {
                on_done.push_back(std::move(done));
            }

            from = current;
            start_velocity = velocity;
            target = next;
            how = std::move(next_how);
            start.reset();
            running = true;

            if (!registered) {
                registered = true;
                detail::register_animation(weak_from_this());
            }
        }

        bool advance(std::chrono::steady_clock::time_point now) override {
            if (!start) {
                start = now;
            }

            const float elapsed = std::chrono::duration<float>(now - *start).count();
            const bool done = std::visit([&](const auto& shape) { return step(shape, elapsed); }, how);

            if (done) {
                current = target;
                velocity = {};
            }

            value.set(traits::from_components(current));
            return !done;
        }

        void finish() override {
            current = target;
            velocity = {};
            value.set(traits::from_components(current));
        }

        bool step(const tween& shape, float elapsed) {
            const float duration = shape.duration.count();

            if (duration <= 0 || elapsed >= duration) {
                return true;
            }

            const float progress = elapsed / duration;
            constexpr float step_size = 1e-3f;
            const float before = std::max(progress - step_size, 0.0f);
            const float after = std::min(progress + step_size, 1.0f);
            const float eased = shape.curve(progress);
            const float slope = (shape.curve(after) - shape.curve(before)) / (after - before) / duration;

            for (auto&& [part, speed, origin, goal] : std::views::zip(current, velocity, from, target)) {
                const float distance = goal - origin;
                part = origin + distance * eased;
                speed = distance * slope;
            }

            return false;
        }

        bool step(const spring& shape, float elapsed) {
            constexpr float rest_distance = 1e-3f;
            constexpr float rest_speed = 1e-2f;
            bool settled = true;

            for (auto&& [part, speed, origin, goal, initial_speed] : std::views::zip(current, velocity, from, target, start_velocity)) {
                const auto [displacement, next_speed] = detail::spring_at(shape, origin - goal, initial_speed, elapsed);
                part = goal + displacement;
                speed = next_speed;
                settled = settled && std::abs(displacement) < rest_distance && std::abs(speed) < rest_speed;
            }

            return settled;
        }
    };

    std::shared_ptr<state> state_;
};

namespace detail {

struct animated_access {
    template <class T>
    static auto& state(const animated<T>& value) {
        return *value.state_;
    }
};

}

template <class Source>
auto animate(Source source, motion how) {
    using T = std::remove_cvref_t<std::invoke_result_t<Source&>>;
    animated<T> result = untracked(source);
    auto& state = detail::animated_access::state(result);
    state.follow.emplace([state = &state, source = std::move(source), how = std::move(how)] mutable {
        state->animate_to(std::invoke(source), how, {});
    });
    return result;
}

float cubic_bezier::operator()(float progress) const {
    if (progress <= 0) {
        return 0;
    }

    if (progress >= 1) {
        return 1;
    }

    const auto bezier = [](float a, float b, float t) {
        const float u = 1 - t;
        return 3 * u * u * t * a + 3 * u * t * t * b + t * t * t;
    };
    const auto slope = [](float a, float b, float t) {
        const float u = 1 - t;
        return 3 * u * u * a + 6 * u * t * (b - a) + 3 * t * t * (1 - b);
    };
    float t = progress;

    for (int i = 0; i < 8; ++i) {
        const float error = bezier(x1, x2, t) - progress;

        if (std::abs(error) < 1e-6f) {
            return bezier(y1, y2, t);
        }

        const float derivative = slope(x1, x2, t);

        if (std::abs(derivative) < 1e-6f) {
            break;
        }

        t -= error / derivative;
    }

    float low = 0;
    float high = 1;
    t = progress;

    for (int i = 0; i < 32; ++i) {
        const float x = bezier(x1, x2, t);

        if (std::abs(x - progress) < 1e-6f) {
            break;
        }

        (x < progress ? low : high) = t;
        t = (low + high) / 2;
    }

    return bezier(y1, y2, t);
}

namespace detail {

std::pair<float, float> spring_at(const spring& shape, float displacement, float velocity, float t) {
    const float response = std::max(shape.response.count(), 1e-3f);
    const float natural = 2 * std::numbers::pi_v<float> / response;
    const float damping = std::max(shape.damping_ratio, 0.0f);

    if (std::abs(damping - 1) < 1e-3f) {
        const float b = velocity + natural * displacement;
        const float decay = std::exp(-natural * t);
        return {(displacement + b * t) * decay, (b - natural * (displacement + b * t)) * decay};
    }

    if (damping < 1) {
        const float decay_rate = damping * natural;
        const float damped = natural * std::sqrt(1 - damping * damping);
        const float a = displacement;
        const float b = (velocity + decay_rate * displacement) / damped;
        const float decay = std::exp(-decay_rate * t);
        const float cos = std::cos(damped * t);
        const float sin = std::sin(damped * t);
        return {
            decay * (a * cos + b * sin),
            decay * ((b * damped - decay_rate * a) * cos - (decay_rate * b + a * damped) * sin),
        };
    }

    const float root = std::sqrt(damping * damping - 1);
    const float r1 = -natural * (damping - root);
    const float r2 = -natural * (damping + root);
    const float c2 = (velocity - r1 * displacement) / (r2 - r1);
    const float c1 = displacement - c2;
    const float e1 = std::exp(r1 * t);
    const float e2 = std::exp(r2 * t);
    return {c1 * e1 + c2 * e2, r1 * c1 * e1 + r2 * c2 * e2};
}

void register_animation(std::weak_ptr<animation_state_base> animation) {
    active_animations.push_back(std::move(animation));
}

}

void ticker::start() const {
    if (detail::reduced_motion) {
        return;
    }

    state_->running = true;

    if (!state_->registered) {
        state_->registered = true;
        detail::register_animation(state_->weak_from_this());
    }
}

bool advance_animations(std::chrono::steady_clock::time_point now) {
    auto& active = detail::active_animations;

    for (std::size_t i = 0; i < active.size(); ++i) {
        const auto animation = active[i].lock();

        if (!animation) {
            continue;
        }

        if (animation->running) {
            if (!detail::reduced_motion && animation->advance(now)) {
                continue;
            }

            if (detail::reduced_motion) {
                animation->finish();
            }
        }

        animation->running = false;
        animation->registered = false;
        active[i].reset();

        for (const auto& done : std::exchange(animation->on_done, {})) {
            detail::invoke_callback(done);
        }
    }

    std::erase_if(active, [](const auto& entry) { return entry.expired(); });
    return animations_running();
}

bool animations_running() {
    return std::ranges::any_of(detail::active_animations, [](const auto& entry) {
        const auto animation = entry.lock();
        return animation && animation->running;
    });
}

}
