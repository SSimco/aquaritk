export module aqr.core:function;

import std;

namespace aqr {

export template <class Signature>
class move_only_function;

template <class T>
inline constexpr bool is_move_only_function = false;

template <class Signature>
inline constexpr bool is_move_only_function<move_only_function<Signature>> = true;

/**
    A callable wrapper that owns a move-only target.
    Calling an empty one is undefined.
*/
template <class R, class... Args>
class move_only_function<R(Args...)> {
    union storage {
        void* heap;
        alignas(std::max_align_t) std::byte buffer[4 * sizeof(void*)];
    };

    struct vtable {
        R (*call)(storage&, Args&&...);
        void (*relocate)(storage& from, storage& to) noexcept;
        void (*destroy)(storage&) noexcept;
    };

    template <class T>
    static constexpr bool stored_locally = sizeof(T) <= sizeof(storage::buffer) && alignof(T) <= alignof(storage) &&
                                           std::is_nothrow_move_constructible_v<T>;

    template <class T>
    static T& target(storage& s) noexcept {
        if constexpr (stored_locally<T>) {
            return *std::launder(reinterpret_cast<T*>(s.buffer));
        } else {
            return *static_cast<T*>(s.heap);
        }
    }

    template <class T>
    static R call(storage& s, Args&&... args) {
        return std::invoke_r<R>(target<T>(s), std::forward<Args>(args)...);
    }

    template <class T>
    static void relocate(storage& from, storage& to) noexcept {
        if constexpr (stored_locally<T>) {
            std::construct_at(reinterpret_cast<T*>(to.buffer), std::move(target<T>(from)));
            std::destroy_at(&target<T>(from));
        } else {
            to.heap = from.heap;
        }
    }

    template <class T>
    static void destroy(storage& s) noexcept {
        if constexpr (stored_locally<T>) {
            std::destroy_at(&target<T>(s));
        } else {
            delete &target<T>(s);
        }
    }

    template <class T>
    static const vtable* table_for() noexcept {
        static constexpr vtable table{&call<T>, &relocate<T>, &destroy<T>};
        return &table;
    }

    template <class T>
    static constexpr bool is_callable = std::is_invocable_r_v<R, T, Args...> && std::is_invocable_r_v<R, T&, Args...>;

public:
    using result_type = R;

    move_only_function() noexcept = default;
    move_only_function(std::nullptr_t) noexcept {}

    template <class F>
        requires(!std::same_as<std::remove_cvref_t<F>, move_only_function> && std::is_constructible_v<std::decay_t<F>, F> && is_callable<std::decay_t<F>>)
    move_only_function(F&& f) {
        using T = std::decay_t<F>;
        if constexpr (std::is_function_v<std::remove_pointer_t<T>> || std::is_member_pointer_v<T> || is_move_only_function<T>) {
            if (f == nullptr) {
                return;
            }
        }

        if constexpr (stored_locally<T>) {
            std::construct_at(reinterpret_cast<T*>(storage_.buffer), std::forward<F>(f));
        } else {
            storage_.heap = new T(std::forward<F>(f));
        }
        table_ = table_for<T>();
    }

    move_only_function(move_only_function&& other) noexcept : table_(std::exchange(other.table_, nullptr)) {
        if (table_) {
            table_->relocate(other.storage_, storage_);
        }
    }

    move_only_function& operator=(move_only_function&& other) noexcept {
        if (this != &other) {
            reset();
            if (other.table_) {
                other.table_->relocate(other.storage_, storage_);
                table_ = std::exchange(other.table_, nullptr);
            }
        }
        return *this;
    }

    move_only_function& operator=(std::nullptr_t) noexcept {
        reset();
        return *this;
    }

    template <class F>
        requires std::is_constructible_v<move_only_function, F>
    move_only_function& operator=(F&& f) {
        return *this = move_only_function(std::forward<F>(f));
    }

    ~move_only_function() { reset(); }

    void swap(move_only_function& other) noexcept {
        auto held = std::move(other);
        other = std::move(*this);
        *this = std::move(held);
    }

    friend void swap(move_only_function& a, move_only_function& b) noexcept { a.swap(b); }

    explicit operator bool() const noexcept { return table_ != nullptr; }

    friend bool operator==(const move_only_function& f, std::nullptr_t) noexcept { return !f; }

    R operator()(Args... args) { return table_->call(storage_, std::forward<Args>(args)...); }

private:
    void reset() noexcept {
        if (auto* table = std::exchange(table_, nullptr)) {
            table->destroy(storage_);
        }
    }

    const vtable* table_ = nullptr;
    storage storage_;
};

}
