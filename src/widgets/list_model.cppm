export module aqr.widgets:list_model;

import std;
import aqr.core;

namespace aqr {

namespace detail {
struct list_model_access;
}

export template <class T>
class list_model;

/** Keys are never reused, so a removed item's key stays invalid. */
export class model_key {
public:
    /** Creates an invalid key that refers to no item. */
    model_key() = default;

    bool operator==(const model_key&) const = default;

private:
    template <class>
    friend class list_model;
    friend struct std::hash<model_key>;

    explicit model_key(std::size_t value) : value_(value) {}

    std::size_t value_ = 0;
};

}

template <>
struct std::hash<aqr::model_key> {
    std::size_t operator()(const aqr::model_key& key) const noexcept { return std::hash<std::size_t>{}(key.value_); }
};

namespace aqr {

/**
    One change to an `aqr::list_model`: an item inserted at `index`, erased from it, or moved from it
    to `to`, or a reset that replaces every item.
*/
export struct list_model_change {
    /** Identifies a change to the model's item order or membership. */
    enum class kind {
        insert,
        erase,
        move,
        reset,
    };

    kind type = kind::reset;
    std::size_t index = 0;
    std::size_t to = 0;
    model_key key;
};

namespace detail {

template <class T>
struct list_model_entry {
    model_key key;
    signal<T> item;

    bool operator==(const list_model_entry& other) const {
        return key == other.key && item.same_source(other.item);
    }
};

}

/**
    A shared reactive list with stable item keys and individual item signals.
    `T` can be incomplete so that an item can hold a model of its own type.
*/
export template <class T>
class list_model {
public:
    /** Creates an empty list model. */
    list_model() : state_(std::make_shared<state>()) { static_assert(std::copyable<T>, "List model items must be copyable."); }

    /** Creates a list model containing the initial values in order. */
    explicit list_model(std::vector<T> values) : list_model() {
        std::vector<detail::list_model_entry<T>> entries;
        entries.reserve(values.size());

        for (auto&& value : values) {
            entries.push_back({state_->allocate_key(), signal<T>(T(std::move(value)))});
        }

        state_->entries.set(std::move(entries));
        state_->record({});
    }

    /** Reads the items as values in model order, tracking the list and its individual item signals. */
    std::vector<T> operator()() const {
        const auto entries = state_->entries();
        std::vector<T> values;
        values.reserve(entries.size());

        for (const auto& entry : entries) {
            values.push_back(entry.item());
        }

        return values;
    }

    /** Returns the current number of items. */
    std::size_t size() const { return state_->entries().size(); }
    /** Returns whether the model contains no items. */
    bool empty() const { return state_->entries().empty(); }

    /** Returns the item signal at a zero-based index. */
    signal<T> at(std::size_t index) const {
        const auto& entries = state_->entries();
        detail::require(index < entries.size(), "List model index is out of range.");
        return entries[index].item;
    }

    /** Returns the stable key of the item at a zero-based index. */
    model_key key_at(std::size_t index) const {
        const auto& entries = state_->entries();
        detail::require(index < entries.size(), "List model index is out of range.");
        return entries[index].key;
    }

    /** Finds the current index of a key, if the item still belongs to the model. */
    std::optional<std::size_t> index_of(model_key key) const {
        const auto& entries = state_->entries();
        const auto found = std::ranges::find(entries, key, &detail::list_model_entry<T>::key);

        if (found == entries.end()) {
            return std::nullopt;
        }

        return static_cast<std::size_t>(found - entries.begin());
    }

    /** Returns the item signal for a key, if the item still belongs to the model. */
    std::optional<signal<T>> find(model_key key) const {
        const auto index = index_of(key);

        if (!index) {
            return std::nullopt;
        }

        return state_->entries()[*index].item;
    }

    /** Returns the item signals in model order. */
    std::vector<signal<T>> items() const {
        return state_->entries() | std::views::transform(&detail::list_model_entry<T>::item) | std::ranges::to<std::vector>();
    }

    /** Appends an item and returns its new signal. */
    signal<T> push_back(T value) const {
        return insert(untracked([&] { return size(); }), std::move(value));
    }

    /** Inserts an item at the given index and returns its new signal. The index may equal the current size. */
    signal<T> insert(std::size_t index, T value) const {
        const auto state = state_;
        detail::require(index <= untracked([&] { return state->entries().size(); }), "List insertion index is out of range.");
        const auto key = state->allocate_key();
        signal<T> item(std::move(value));
        state->entries.update([&](auto& entries) {
            entries.insert(entries.begin() + static_cast<std::ptrdiff_t>(index), {key, item});
        });
        state->record({.type = change::kind::insert, .index = index, .key = key});
        return item;
    }

    /** Changes an item's value while preserving its key and signal. */
    void set(std::size_t index, T value) const {
        const auto item = untracked([&] { return at(index); });
        item.set(std::move(value));
    }

    /** Passes a copy of the item to `fn`, then writes the changed copy back to its signal. */
    template <std::invocable<T&> Func>
    void update(std::size_t index, Func&& fn) const {
        const auto item = untracked([&] { return at(index); });
        auto value = untracked([&] { return item(); });
        detail::invoke_callback(std::forward<Func>(fn), value);
        item.set(std::move(value));
    }

    /** Removes the item at the given index and invalidates its key. */
    void erase(std::size_t index) const {
        const auto state = state_;
        const auto key = untracked([&] {
            const auto& entries = state->entries();
            detail::require(index < entries.size(), "List removal index is out of range.");
            return entries[index].key;
        });
        state->entries.update([&](auto& entries) { entries.erase(entries.begin() + static_cast<std::ptrdiff_t>(index)); });
        state->record({.type = change::kind::erase, .index = index, .key = key});
    }

    /** Moves an item to its new index while preserving its key and signal. */
    void move(std::size_t from, std::size_t to) const {
        const auto state = state_;
        const auto key = untracked([&] {
            const auto& entries = state->entries();
            detail::require(from < entries.size() && to < entries.size(), "List move index is out of range.");
            return entries[from].key;
        });

        if (from == to) {
            return;
        }

        state->entries.update([&](auto& entries) {
            const auto first = entries.begin() + static_cast<std::ptrdiff_t>(std::min(from, to));
            const auto last = entries.begin() + static_cast<std::ptrdiff_t>(std::max(from, to)) + 1;

            if (from < to) {
                std::rotate(first, first + 1, last);
            } else {
                std::rotate(first, last - 1, last);
            }
        });
        state->record({.type = change::kind::move, .index = from, .to = to, .key = key});
    }

    /** Removes all items and invalidates their keys. */
    void clear() const {
        if (untracked([&] { return state_->entries().empty(); })) {
            return;
        }

        state_->entries.set({});
        state_->record({});
    }

private:
    friend struct detail::list_model_access;

    using change = list_model_change;

    struct state {
        static constexpr std::size_t kept_changes = 256;

        signal<std::vector<detail::list_model_entry<T>>> entries{std::vector<detail::list_model_entry<T>>{}};
        std::size_t next_key = 1;
        std::deque<change> changes;
        std::size_t version = 0;

        void record(change value) {
            changes.push_back(value);
            ++version;

            if (changes.size() > kept_changes) {
                changes.pop_front();
            }
        }

        model_key allocate_key() {
            detail::require(next_key != std::numeric_limits<std::size_t>::max(), "List model keys are exhausted.");
            return model_key(next_key++);
        }
    };

    std::shared_ptr<state> state_;
};

/** Deduces the model's item type from the vector. */
export template <class T>
list_model(std::vector<T>) -> list_model<T>;

namespace detail {

struct list_model_access {
    template <std::copyable T>
    static const std::vector<list_model_entry<T>>& entries(const list_model<T>& model) {
        return model.state_->entries();
    }

    template <std::copyable T>
    static std::size_t version(const list_model<T>& model) {
        return model.state_->version;
    }

    template <std::copyable T>
    static std::optional<std::vector<list_model_change>> changes_since(const list_model<T>& model, std::size_t version) {
        const auto& state = *model.state_;

        if (version > state.version || state.version - version > state.changes.size()) {
            return std::nullopt;
        }

        return std::vector(state.changes.end() - static_cast<std::ptrdiff_t>(state.version - version), state.changes.end());
    }
};

}

}
